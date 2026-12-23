/* Feature 010: writes the trips in numbers into the "trips" partition and gives them back over the console.
 * See trip_service.h and specs/010-trip-log. */
#include "trip_service.h"

#if CONFIG_BRINGUP_TRIP_LOG

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "alert_service.h"
#include "bringup_config.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "trip";

enum { JOB_LIST = 0x80, JOB_DUMP, JOB_ERASE }; /* beside trip_rec_type_t in item_t.type */

typedef struct {
    uint8_t type;
    uint8_t data[TRIP_DATA];
} item_t;

static const esp_partition_t *s_part;
static trip_log_t s_log;              /* the trip task only, once it runs */
static QueueHandle_t s_q;
static atomic_uint s_dropped;         /* records that found the queue full */
static uint8_t s_work[TRIP_SECTOR];   /* a sector being looked at */
static uint8_t s_read[TRIP_SECTOR];   /* the sector being given to the PC */

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

/* ---------------------------------------------------------------- flash */
static bool part_read(void *ctx, uint32_t offset, void *to, uint32_t n)
{
    return esp_partition_read((const esp_partition_t *)ctx, offset, to, n) == ESP_OK;
}

static bool part_write(void *ctx, uint32_t offset, const void *from, uint32_t n)
{
    return esp_partition_write((const esp_partition_t *)ctx, offset, from, n) == ESP_OK;
}

static bool part_erase(void *ctx, uint32_t offset)
{
    return esp_partition_erase_range((const esp_partition_t *)ctx, offset, TRIP_SECTOR) == ESP_OK;
}

/* ---------------------------------------------------------------- to the PC */
static void base64(char *to, const uint8_t *p, unsigned n) /* n: a multiple of 3 */
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (unsigned i = 0; i < n; i += 3U) {
        const uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1U] << 8 | p[i + 2U];
        for (int k = 3; k >= 0; k--) *to++ = A[(v >> (6 * k)) & 63U];
    }
    *to = '\0';
}

static void store_waiting(void)
{
    item_t item;
    while (xQueuePeek(s_q, &item, 0) == pdTRUE && item.type < JOB_LIST) {
        (void)xQueueReceive(s_q, &item, 0);
        (void)trip_log_put(&s_log, (trip_rec_type_t)item.type, item.data);
    }
}

/* one line per start of the device: how long it ran and what happened */
static void list(void)
{
    trip_reader_t r;
    trip_reader_init(&s_log, &r);
    struct {
        uint32_t boot, seconds, watched, alarms, yawns, advice, last_s;
    } one = {0};
    unsigned n = 0, items = 0;
    for (;;) {
        const uint8_t *p = trip_reader_next(&s_log, &r, s_read);
        if (p == NULL || r.boot != one.boot) {
            if (one.seconds > 0U || one.last_s > 0U) {
                ESP_LOGI(TAG, "TRIP_ITEM start=%u seconds=%u watched=%u alarms=%u yawns=%u advice=%u last_s=%u%s", (unsigned)one.boot,
                         (unsigned)one.seconds, (unsigned)one.watched, (unsigned)one.alarms, (unsigned)one.yawns,
                         (unsigned)one.advice, (unsigned)one.last_s, one.boot == s_log.boot ? " now=1" : "");
                items++;
            }
            memset(&one, 0, sizeof one);
            if (p == NULL) break;
            one.boot = r.boot;
        }
        if (p[0] != TRIP_REC_BOOT) one.last_s = (uint32_t)p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16;
        if (p[0] == TRIP_REC_SECOND) {
            one.seconds++;
            one.watched += (p[4] & 8U) != 0U && p[5] > 0U;
        } else if (p[0] == TRIP_REC_EVENT) {
            one.alarms += p[4] == TRIP_EV_STATE && p[7] == ALERT_PHASE_ALARM;
            one.yawns += p[4] == TRIP_EV_YAWN;
            one.advice += p[4] == TRIP_EV_ADVICE;
        }
        if (++n % 2000U == 0U) { /* let the others work */
            store_waiting();
            vTaskDelay(1);
        }
    }
    ESP_LOGI(TAG, "TRIP_LIST_END items=%u room_s=%u lost=%u", items, (unsigned)trip_log_room_s(&s_log),
             (unsigned)(s_log.lost + atomic_load(&s_dropped)));
}

/* every record of one start, three to a line; i counts the lines, so that the PC notices a missing one */
static void dump(uint32_t boot)
{
    trip_reader_t r;
    trip_reader_init(&s_log, &r);
    uint8_t three[3U * TRIP_REC];
    char text[4U * TRIP_REC + 1U];
    unsigned have = 0, line = 0, records = 0;
    for (;;) {
        const uint8_t *p = trip_reader_next(&s_log, &r, s_read);
        if (p != NULL && r.boot != boot) continue;
        if (p != NULL) {
            memcpy(three + have++ * TRIP_REC, p, TRIP_REC);
            records++;
        } else {
            memset(three + have * TRIP_REC, 0, sizeof three - have * TRIP_REC); /* type 0: not a record */
        }
        if (have == 3U || (p == NULL && have > 0U)) {
            base64(text, three, sizeof three);
            ESP_LOGI(TAG, "TRIP_DATA i=%u %s", line++, text);
            have = 0U;
            if (line % 10U == 0U) {
                store_waiting();
                vTaskDelay(1);
            }
        }
        if (p == NULL) break;
    }
    ESP_LOGI(TAG, "TRIP_DUMP_END start=%u records=%u lines=%u", (unsigned)boot, records, line);
}

static void erase_all(void)
{
    unsigned n = 0;
    (void)trip_log_fresh(&s_log);
    while (trip_log_forget_one(&s_log, s_work)) {
        n++;
        store_waiting();
        vTaskDelay(pdMS_TO_TICKS(TRIP_ERASE_PAUSE_MS));
    }
    ESP_LOGI(TAG, "TRIP_ERASED sectors=%u", n);
}

/* ---------------------------------------------------------------- task */
static void trip_task(void *arg)
{
    (void)arg;
    uint64_t topped_ms = 0;
    for (;;) {
        item_t item;
        if (xQueueReceive(s_q, &item, pdMS_TO_TICKS(1000)) == pdTRUE) {
            switch (item.type) {
            case JOB_LIST: list(); break;
            case JOB_DUMP: dump((uint32_t)item.data[0] | (uint32_t)item.data[1] << 8 | (uint32_t)item.data[2] << 16); break;
            case JOB_ERASE: erase_all(); break;
            default: (void)trip_log_put(&s_log, (trip_rec_type_t)item.type, item.data); break;
            }
        }
        /* a very long drive: more room is erased while nobody sits there, one sector a second */
        const uint64_t now = now_ms();
        if (alert_service_phase() == ALERT_PHASE_NO_FACE && trip_log_room_s(&s_log) < TRIP_AHEAD_S &&
            now - topped_ms >= 1000U) {
            topped_ms = now;
            (void)trip_log_erase_ahead(&s_log, s_log.blank + 1U, s_work);
        }
    }
}

/* ---------------------------------------------------------------- public */
void trip_service_start(void)
{
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)TRIP_PARTITION_SUBTYPE, "trips");
    if (s_part == NULL) {
        ESP_LOGW(TAG, "TRIP_READY result=no_partition: trips are not recorded");
        return;
    }
    const trip_flash_t flash = {s_part->size / TRIP_SECTOR, part_read, part_write, part_erase, (void *)s_part};
    const uint64_t t0 = now_ms();
    bool ok = trip_log_open(&s_log, &flash, (uint8_t)esp_reset_reason(), s_work);
    const uint32_t want = TRIP_AHEAD_S / TRIP_PER_SECTOR + 1U;
    unsigned calls = 0;
    while (ok && now_ms() - t0 < TRIP_BOOT_ERASE_MS && trip_log_erase_ahead(&s_log, want, s_work)) calls++;
    s_q = ok ? xQueueCreate(TRIP_QUEUE_DEPTH, sizeof(item_t)) : NULL;
    ok = ok && s_q != NULL &&
         xTaskCreate(trip_task, "trip", TRIP_TASK_STACK_BYTES, NULL, TRIP_TASK_PRIORITY, NULL) == pdPASS;
    if (!ok) s_q = NULL;
    ESP_LOGI(TAG, "TRIP_READY result=%s start=%u sectors=%u room_s=%u erased=%u ms=%u", ok ? "ok" : "failed",
             (unsigned)s_log.boot, (unsigned)flash.sectors, (unsigned)trip_log_room_s(&s_log), calls,
             (unsigned)(now_ms() - t0));
}

static void send(const item_t *item)
{
    if (s_q == NULL || xQueueSend(s_q, item, 0) != pdTRUE) atomic_fetch_add(&s_dropped, 1U);
}

void trip_service_frame(const trip_frame_t *f, uint64_t at_ms)
{
    static trip_second_t second;
    item_t item = {.type = TRIP_REC_SECOND};
    if (trip_second_frame(&second, at_ms, f, item.data)) send(&item);
}

void trip_service_event(trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    item_t item = {.type = TRIP_REC_EVENT};
    trip_event(item.data, now_ms(), code, a, b, c, d);
    send(&item);
}

bool trip_service_command(const char *cmd)
{
    item_t item = {0};
    if (strcmp(cmd, "TRIP LIST") == 0) {
        item.type = JOB_LIST;
    } else if (strcmp(cmd, "TRIP ERASE ALL") == 0) {
        item.type = JOB_ERASE;
    } else if (strncmp(cmd, "TRIP DUMP ", 10) == 0) {
        const unsigned long n = strtoul(cmd + 10, NULL, 10);
        item.type = JOB_DUMP;
        for (int i = 0; i < 3; i++) item.data[i] = (uint8_t)(n >> (8 * i));
    } else {
        return false;
    }
    send(&item);
    return true;
}

#endif
