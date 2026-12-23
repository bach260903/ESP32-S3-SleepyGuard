/* Feature 010: components/trip_log against a flash that behaves like the real one: writing only clears bits, erasing
 * works on whole sectors, and the power may go in the middle of either. gcc -std=c11 -Wall -Wextra -Werror. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "trip_log.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            if (s_fail < 40) printf("FAIL %s (line %d)\n", msg, __LINE__); \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

/* ---------------------------------------------------------------- flash */
#define SECTORS 8U
static uint8_t s_mem[SECTORS * TRIP_SECTOR];
static uint8_t s_buf[TRIP_SECTOR];
static unsigned s_erases, s_writes, s_looked; /* s_looked: whole sectors read */
static long s_power = -1; /* bytes that can still be written or erased before the power goes; -1: no end */
static bool s_broken;     /* the flash answers with errors */

static bool f_read(void *ctx, uint32_t off, void *to, uint32_t n)
{
    (void)ctx;
    CHECK(off + n <= sizeof s_mem, "read inside the partition");
    s_looked += n == TRIP_SECTOR;
    memcpy(to, s_mem + off, n);
    return true;
}

static bool f_write(void *ctx, uint32_t off, const void *from, uint32_t n)
{
    (void)ctx;
    CHECK(off + n <= sizeof s_mem && off / TRIP_SECTOR == (off + n - 1U) / TRIP_SECTOR, "write inside one sector");
    if (s_broken) return false;
    s_writes++;
    const uint8_t *p = from;
    for (uint32_t i = 0; i < n; i++) {
        if (s_power == 0) {
            if (i < n) s_mem[off + i] &= (uint8_t)(p[i] | (uint8_t)rand()); /* a byte half written */
            return false;
        }
        CHECK((s_mem[off + i] & p[i]) == p[i], "only blank bytes are written");
        s_mem[off + i] &= p[i];
        if (s_power > 0) s_power--;
    }
    return true;
}

static bool f_erase(void *ctx, uint32_t off)
{
    (void)ctx;
    CHECK(off % TRIP_SECTOR == 0U && off < sizeof s_mem, "erase a whole sector");
    if (s_broken) return false;
    s_erases++;
    for (uint32_t i = 0; i < TRIP_SECTOR; i++) {
        if (s_power == 0) return false;
        s_mem[off + i] = 0xffU;
        if (s_power > 0 && i % 64U == 0U) s_power--;
    }
    return true;
}

static const trip_flash_t FLASH = {SECTORS, f_read, f_write, f_erase, NULL};

static void put_n(trip_log_t *t, uint32_t n)
{
    uint8_t d[TRIP_DATA] = {0};
    memcpy(d, &n, 4);
    (void)trip_log_put(t, TRIP_REC_EVENT, d);
}

static uint32_t num(const uint8_t *r)
{
    uint32_t n;
    memcpy(&n, r + 1, 4);
    return n;
}

/* every EVENT record in the log is in order and without gaps; returns how many, the first and the last number */
static uint32_t read_back(const trip_log_t *t, uint32_t *first, uint32_t *last, uint32_t *gaps, uint32_t *boots)
{
    static uint8_t buf[TRIP_SECTOR];
    trip_reader_t r;
    trip_reader_init(t, &r);
    uint32_t n = 0;
    *gaps = *boots = 0;
    const uint8_t *p;
    while ((p = trip_reader_next(t, &r, buf)) != NULL) {
        if (p[0] == TRIP_REC_BOOT) (*boots)++;
        if (p[0] != TRIP_REC_EVENT) continue;
        const uint32_t v = num(p);
        if (n == 0U) *first = v;
        else if (v != *last + 1U) {
            (*gaps)++;
            CHECK(v > *last, "never back in time");
        }
        *last = v;
        n++;
    }
    return n;
}

static void test_basic(void)
{
    memset(s_mem, 0xff, sizeof s_mem);
    trip_log_t t;
    CHECK(trip_log_open(&t, &FLASH, 1, s_buf) && t.boot == 1U, "blank flash: first start");
    CHECK(trip_log_room_s(&t) == TRIP_PER_SECTOR - 1U, "room in the first sector");
    uint32_t first = 0, last = 0, gaps, boots;
    CHECK(read_back(&t, &first, &last, &gaps, &boots) == 0U && boots == 1U, "one BOOT record");
    for (uint32_t i = 1; i <= 100; i++) put_n(&t, i);
    CHECK(trip_log_open(&t, &FLASH, 3, s_buf) && t.boot == 2U, "second start");
    for (uint32_t i = 101; i <= 200; i++) put_n(&t, i);
    CHECK(read_back(&t, &first, &last, &gaps, &boots) == 200U && first == 1U && last == 200U && gaps == 0U && boots == 2U,
          "all records of both starts, in order");
    /* which start a record belongs to */
    trip_reader_t r;
    trip_reader_init(&t, &r);
    const uint8_t *p;
    while ((p = trip_reader_next(&t, &r, s_buf)) != NULL) {
        if (p[0] == TRIP_REC_EVENT) CHECK(r.boot == (num(p) <= 100U ? 1U : 2U), "record belongs to its start");
        if (p[0] == TRIP_REC_BOOT) CHECK(p[5] == (r.boot == 1U ? 1U : 3U), "reason of the reset");
    }
    trip_flash_t small = FLASH;
    small.sectors = 3U;
    CHECK(!trip_log_open(&t, &small, 1, s_buf), "too few sectors");
    uint8_t d[TRIP_DATA] = {0};
    CHECK(!trip_log_put(&t, TRIP_REC_EVENT, d) && t.lost == 1U, "and then nothing is written");
    /* rubbish in the flash (another firmware's data) */
    for (uint32_t i = 0; i < sizeof s_mem; i++) s_mem[i] = (uint8_t)rand();
    CHECK(trip_log_open(&t, &FLASH, 1, s_buf) && t.boot == 1U, "rubbish: starts over");
    for (uint32_t i = 1; i <= 3000; i++) put_n(&t, i);
    CHECK(read_back(&t, &first, &last, &gaps, &boots) > 1200U && last == 3000U && gaps == 0U, "and works");
}

static void test_ring(void)
{
    memset(s_mem, 0xff, sizeof s_mem);
    trip_log_t t;
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    uint32_t first = 0, last = 0, gaps, boots;
    for (uint32_t i = 1; i <= 20000; i++) {
        put_n(&t, i);
        if (i % 700U == 0U) {
            const uint32_t n = read_back(&t, &first, &last, &gaps, &boots);
            CHECK(last == i && gaps == 0U, "newest there, no gap");
            CHECK(n == i || n >= (SECTORS - 1U) * TRIP_PER_SECTOR - 1U, "only the oldest sector is given up");
        }
    }
    CHECK(t.lost == 0U, "nothing lost");
    /* erased ahead: no erase while records are written */
    unsigned calls = 0;
    while (trip_log_erase_ahead(&t, 3U, s_buf)) calls++;
    CHECK(t.blank == 3U && calls <= 3U && calls >= 2U, "three sectors erased ahead");
    CHECK(trip_log_room_s(&t) >= 3U * TRIP_PER_SECTOR, "room for them");
    const unsigned e = s_erases;
    for (uint32_t i = 20001; i <= 20001 + 3U * TRIP_PER_SECTOR; i++) put_n(&t, i);
    CHECK(s_erases == e, "no erase meanwhile");
    CHECK(!trip_log_erase_ahead(&t, 0U, s_buf), "nothing asked for");
    /* the blank ones are found again after a start, without erasing them once more */
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    while (trip_log_erase_ahead(&t, 4U, s_buf)) {}
    const unsigned e2 = s_erases;
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    while (trip_log_erase_ahead(&t, 4U, s_buf)) {}
    CHECK(s_erases == e2 && t.blank == 4U, "blank sectors are not erased again");
    while (trip_log_erase_ahead(&t, 1000U, s_buf)) {}
    CHECK(t.blank == SECTORS - 2U && read_back(&t, &first, &last, &gaps, &boots) > 0U, "one old sector always stays");
}

/* the power goes at a random moment, thousands of times */
static void test_power(void)
{
    memset(s_mem, 0xff, sizeof s_mem);
    uint32_t n = 0, done = 0, boots_seen = 0;
    for (unsigned k = 0; k < 4000; k++) {
        srand(k);
        trip_log_t t;
        s_power = rand() % 9000;
        const uint32_t began = n;
        if (trip_log_open(&t, &FLASH, 1, s_buf) || s_power != 0) {
            CHECK(t.boot > boots_seen, "starts are counted up");
            while (s_power != 0) {
                if (rand() % 40 == 0) (void)trip_log_erase_ahead(&t, (uint32_t)rand() % 4U, s_buf);
                if (s_power == 0) break;
                put_n(&t, ++n);
                if (s_power != 0) done = n;
            }
        }
        s_power = -1;
        /* what a PC would read now */
        trip_log_t r;
        uint8_t copy[sizeof s_mem];
        memcpy(copy, s_mem, sizeof s_mem);
        CHECK(trip_log_open(&r, &FLASH, 1, s_buf), "the log opens after every power cut");
        boots_seen = r.boot - 1U;
        uint32_t first = 0, last = 0, gaps, boots;
        const uint32_t got = read_back(&r, &first, &last, &gaps, &boots);
        if (done > 0U) {
            CHECK(got > 0U && last >= done, "every finished record of the last start is there");
            CHECK(last <= n, "and nothing that was never written");
        }
        CHECK(gaps <= 64U, "few gaps"); /* each cut may cost the record being written */
        (void)began;
        memcpy(s_mem, copy, sizeof s_mem); /* the next start finds what the cut left */
    }
    CHECK(n > 20000U, "enough was written to go round the ring many times");
}

static void test_errors(void)
{
    memset(s_mem, 0xff, sizeof s_mem);
    trip_log_t t;
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    s_broken = true;
    const unsigned w = s_writes;
    for (uint32_t i = 0; i < 100; i++) put_n(&t, i);
    CHECK(!t.ok && t.lost == 100U && s_writes == w, "a dead flash is given up after a few errors");
    s_broken = false;
    CHECK(trip_log_open(&t, &FLASH, 1, s_buf), "and tried again at the next start");
    s_broken = true;
    for (uint32_t i = 0; i < 5; i++) put_n(&t, i);
    s_broken = false;
    put_n(&t, 5);
    CHECK(t.ok && t.lost == 5U && t.failed == 0U, "a few errors are survived");
}

static void test_forget(void)
{
    memset(s_mem, 0xff, sizeof s_mem);
    trip_log_t t;
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    for (uint32_t i = 1; i <= 1000; i++) put_n(&t, i);
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    for (uint32_t i = 1001; i <= 1010; i++) put_n(&t, i);
    CHECK(trip_log_fresh(&t), "go on in a new sector");
    unsigned n = 0;
    s_looked = 0U;
    while (trip_log_forget_one(&t, s_buf)) n++;
    CHECK(s_looked < SECTORS, "each sector is looked at once: a full log is not read again for every sector");
    CHECK(trip_log_room_s(&t) == TRIP_PER_SECTOR - 1U + (SECTORS - 1U) * TRIP_PER_SECTOR, "and all of them are free now");
    uint32_t first = 0, last = 0, gaps, boots;
    CHECK(n >= 4U && n < SECTORS && read_back(&t, &first, &last, &gaps, &boots) == 0U && boots == 1U, "nothing old is left");
    for (uint32_t i = 0; i < sizeof s_mem; i++) {
        if (i / TRIP_SECTOR != t.sector && s_mem[i] != 0xffU) {
            CHECK(false, "not even in the flash itself");
            break;
        }
    }
    CHECK(t.boot == 2U, "the count of starts goes on");
    put_n(&t, 1011);
    (void)trip_log_open(&t, &FLASH, 1, s_buf);
    CHECK(t.boot == 3U && read_back(&t, &first, &last, &gaps, &boots) == 1U && first == 1011U, "recording goes on");
}

static void test_records(void)
{
    trip_second_t s = {0};
    uint8_t d[TRIP_DATA];
    memset(d, 0xee, sizeof d);
    trip_frame_t f = {.face = true, .eyes = true, .closed = false, .away = false, .p = 0.02f, .p_yawn = 0.1f, .d = 27.4f,
                      .cx = 161.0f, .cy = 85.0f, .yaw = -0.31f, .phase = 0, .level = 1, .monitoring = true};
    for (uint64_t t = 70000; t < 71000; t += 50U) {
        f.closed = t >= 70750U;
        f.p = f.closed ? 0.98f : 0.02f;
        f.away = t < 70100U;
        f.p_yawn = t == 70500U ? 0.77f : 0.1f;
        CHECK(!trip_second_frame(&s, t, &f, d), "nothing to write within a second");
    }
    f.phase = 1;
    CHECK(trip_second_frame(&s, 71010, &f, d), "the next second: a record of the last one");
    CHECK(d[0] == 70U && d[1] == 0U && d[2] == 0U, "its time");
    CHECK(d[3] == (0U | 8U | 1U << 4), "phase, monitoring, level at its end");
    CHECK(d[4] == 100U && d[5] == 25U && d[6] == 26U && d[7] == 77U, "face, closed, mean p, yawn");
    CHECK(d[8] == 27U && d[9] == 81U && d[10] == 85U && d[11] == 10U && d[12] == 20U && (int8_t)d[13] == -31, "posture");
    /* no face for a while, then a gap without pictures */
    f.face = f.eyes = false;
    (void)trip_second_frame(&s, 72000, &f, d);
    CHECK(trip_second_frame(&s, 73000, &f, d) && d[0] == 72U && d[4] == 0U && d[5] == 255U && d[6] == 255U && d[7] == 255U &&
              d[8] == 0U && d[11] == 255U && d[12] == 1U, "no face: nothing that looks like a reading");
    CHECK(trip_second_frame(&s, 100000000, &f, d) && d[0] == 73U, "after a gap: the last second that had pictures");
    CHECK(trip_second_frame(&s, 100001000, &f, d) && (d[0] | d[1] << 8 | d[2] << 16) == 100000, "seconds up to 194 days");
    trip_event(d, 65432123, TRIP_EV_CALIB, 345, 20, 70000, 2);
    CHECK((d[0] | d[1] << 8 | d[2] << 16) == 65432 && d[3] == TRIP_EV_CALIB && (d[4] | d[5] << 8) == 345 && d[6] == 20U &&
              (d[8] | d[9] << 8) == 65535 && d[10] == 2U && d[12] == 123U, "event");
}

int main(void)
{
    test_basic();
    test_ring();
    test_power();
    test_errors();
    test_forget();
    test_records();
    printf("TRIP_LOG_TESTS %s failures=%d erases=%u writes=%u\n", s_fail ? "FAIL" : "PASS", s_fail, s_erases, s_writes);
    return s_fail ? 1 : 0;
}
