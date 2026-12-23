/* Feature 010: trips in numbers in a ring of flash sectors. See include/trip_log.h. */
#include "trip_log.h"

#include <string.h>

#define TRIP_MAGIC 0x31505254U /* "TRP1" */
#define TRIP_MAX_FAILED 8U     /* flash errors in a row: give up, the device has more important things to do */
#define NONE 255U              /* a value that was not read */

static uint8_t crc8(const uint8_t *p, uint32_t n)
{
    uint8_t c = 0x5a; /* not 0: a record of zeros must not look good */
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (uint8_t)((c & 0x80U) ? (c << 1) ^ 0x07 : c << 1);
    }
    return c == 0xffU ? 0xfeU : c; /* 0xff: not written yet */
}

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool blank_bytes(const uint8_t *p, uint32_t n)
{
    while (n--) {
        if (*p++ != 0xffU) return false;
    }
    return true;
}

/* sector header: magic, number, start of the device, version, check byte */
static bool header_ok(const uint8_t *h)
{
    return get32(h) == TRIP_MAGIC && h[12] == 1U && h[15] == crc8(h, 15U);
}

static bool good(const uint8_t *r)
{
    return r[0] >= TRIP_REC_BOOT && r[0] <= TRIP_REC_EVENT && r[15] == crc8(r, 15U);
}

static bool flash_result(trip_log_t *t, bool ok)
{
    if (ok) {
        t->failed = 0U;
    } else if (++t->failed >= TRIP_MAX_FAILED) {
        t->ok = false;
    }
    return ok;
}

/* 16 bytes with the check byte last and on its own: when the power goes while the others are being written, it is
 * still 0xff, and the half written record can never look good */
static bool write_checked(trip_log_t *t, uint32_t at, uint8_t r[TRIP_REC])
{
    r[15] = crc8(r, 15U);
    return flash_result(t, t->f.write(t->f.ctx, at, r, 15U) && t->f.write(t->f.ctx, at + 15U, r + 15, 1U));
}

static uint32_t behind(const trip_log_t *t, uint32_t n)
{
    return (t->sector + n) % t->f.sectors;
}

static bool erase(trip_log_t *t, uint32_t sector)
{
    return flash_result(t, t->f.erase(t->f.ctx, sector * TRIP_SECTOR));
}

/* starts the next sector (the first one of an empty log) */
static bool new_sector(trip_log_t *t)
{
    const uint32_t s = t->started ? behind(t, 1U) : t->sector;
    if (t->blank == 0U) {
        if (!erase(t, s)) return false;
        t->blank = 1U;
    }
    uint8_t h[TRIP_REC];
    memset(h, 0xff, sizeof h);
    put32(h, TRIP_MAGIC);
    put32(h + 4, t->seq + 1U);
    put32(h + 8, t->boot);
    h[12] = 1U;
    t->blank--;
    t->sector = s;
    t->started = true;
    t->seq++;
    t->next = 0U;
    if (!write_checked(t, s * TRIP_SECTOR, h)) {
        t->next = TRIP_PER_SECTOR; /* a sector without a header is never read: take the next one */
        return false;
    }
    return true;
}

bool trip_log_put(trip_log_t *t, trip_rec_type_t type, const uint8_t data[TRIP_DATA])
{
    if (!t->ok || ((!t->started || t->next >= TRIP_PER_SECTOR) && !new_sector(t))) {
        t->lost++;
        return false;
    }
    uint8_t r[TRIP_REC];
    r[0] = (uint8_t)type;
    memcpy(r + 1, data, TRIP_DATA);
    const uint32_t at = t->sector * TRIP_SECTOR + (t->next + 1U) * TRIP_REC;
    t->next++; /* also after an error: a half written record cannot be written again */
    if (!write_checked(t, at, r)) {
        t->lost++;
        return false;
    }
    return true;
}

bool trip_log_open(trip_log_t *t, const trip_flash_t *f, uint8_t reset_reason, uint8_t *buf)
{
    memset(t, 0, sizeof *t);
    t->f = *f;
    if (f->sectors < 4U || f->read == NULL || f->write == NULL || f->erase == NULL) return false;
    t->ok = true;
    uint8_t h[TRIP_REC];
    for (uint32_t s = 0; s < f->sectors; s++) {
        if (!f->read(f->ctx, s * TRIP_SECTOR, h, sizeof h)) {
            t->ok = false;
            return false;
        }
        if (header_ok(h) && (!t->started || get32(h + 4) > t->seq)) {
            t->started = true;
            t->sector = s;
            t->seq = get32(h + 4);
            t->boot = get32(h + 8);
        }
    }
    if (t->started) {
        if (!f->read(f->ctx, t->sector * TRIP_SECTOR, buf, TRIP_SECTOR)) {
            t->ok = false;
            return false;
        }
        /* behind the last slot that is not blank: a torn record keeps its place */
        t->next = TRIP_PER_SECTOR;
        while (t->next > 0U && blank_bytes(buf + t->next * TRIP_REC, TRIP_REC)) t->next--;
        for (uint32_t i = 0; i < t->next; i++) {
            const uint8_t *r = buf + (i + 1U) * TRIP_REC;
            if (good(r) && r[0] == TRIP_REC_BOOT) t->boot = get32(r + 1);
        }
    }
    t->boot++;
    uint8_t d[TRIP_DATA];
    trip_boot(d, t->boot, reset_reason);
    return trip_log_put(t, TRIP_REC_BOOT, d);
}

bool trip_log_erase_ahead(trip_log_t *t, uint32_t want, uint8_t *buf)
{
    if (want > t->f.sectors - 2U) want = t->f.sectors - 2U;
    while (t->ok && t->started && t->blank < want) {
        const uint32_t s = behind(t, t->blank + 1U);
        if (!flash_result(t, t->f.read(t->f.ctx, s * TRIP_SECTOR, buf, TRIP_SECTOR))) return true;
        if (!blank_bytes(buf, TRIP_SECTOR)) {
            if (erase(t, s)) t->blank++;
            return true;
        }
        t->blank++; /* erased already */
    }
    return false;
}

uint32_t trip_log_room_s(const trip_log_t *t)
{
    return t->ok && t->started ? (TRIP_PER_SECTOR - t->next) + t->blank * TRIP_PER_SECTOR : 0U;
}

bool trip_log_fresh(trip_log_t *t)
{
    if (!t->started) return false;
    t->next = TRIP_PER_SECTOR;
    uint8_t d[TRIP_DATA];
    trip_boot(d, t->boot, NONE);
    return trip_log_put(t, TRIP_REC_BOOT, d);
}

bool trip_log_forget_one(trip_log_t *t, uint8_t *buf)
{
    for (uint32_t i = t->blank + 1U; t->ok && t->started && i < t->f.sectors; i++) {
        const uint32_t s = behind(t, i);
        if (!flash_result(t, t->f.read(t->f.ctx, s * TRIP_SECTOR, buf, TRIP_SECTOR))) return true;
        const bool next = i == t->blank + 1U; /* right behind the ones that are known to be blank: one more of them */
        if (blank_bytes(buf, TRIP_SECTOR)) {
            t->blank += next;
            continue;
        }
        if (erase(t, s)) t->blank += next;
        return true;
    }
    return false;
}

void trip_reader_init(const trip_log_t *t, trip_reader_t *r)
{
    memset(r, 0, sizeof *r);
    r->newest = t->sector;
}

const uint8_t *trip_reader_next(const trip_log_t *t, trip_reader_t *r, uint8_t *buf)
{
    if (!t->started) return NULL;
    for (;;) {
        if (r->rec == 0U) {
            if (r->i >= t->f.sectors) return NULL;
            r->sector = (r->newest + ++r->i) % t->f.sectors; /* behind the newest one comes the oldest, or a blank one */
            if (!t->f.read(t->f.ctx, r->sector * TRIP_SECTOR, buf, TRIP_SECTOR) || !header_ok(buf)) continue;
            r->boot = get32(buf + 8);
            r->rec = 1U;
        }
        while (r->rec <= TRIP_PER_SECTOR) {
            const uint8_t *p = buf + r->rec++ * TRIP_REC;
            if (!good(p)) continue;
            if (p[0] == TRIP_REC_BOOT) r->boot = get32(p + 1);
            return p;
        }
        r->rec = 0U;
    }
}

/* ---------------------------------------------------------------- records */
static uint8_t byte_of(float v)
{
    return v <= 0.0f ? 0U : (v >= 254.0f ? 254U : (uint8_t)(v + 0.5f));
}

static uint8_t percent(uint32_t part, uint32_t all)
{
    return all ? (uint8_t)((200U * part + all) / (2U * all)) : NONE;
}

static void put24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
}

static void put16(uint8_t *p, uint32_t v)
{
    if (v > 0xffffU) v = 0xffffU;
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* 0..2 second, 3 code, 4..11 a b c d, 12..13 ms */
void trip_event(uint8_t data[TRIP_DATA], uint64_t at_ms, trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    put24(data, (uint32_t)(at_ms / 1000U));
    data[3] = (uint8_t)code;
    put16(data + 4, a);
    put16(data + 6, b);
    put16(data + 8, c);
    put16(data + 10, d);
    put16(data + 12, (uint32_t)(at_ms % 1000U));
}

void trip_boot(uint8_t data[TRIP_DATA], uint32_t boot, uint8_t reset_reason)
{
    memset(data, 0, TRIP_DATA);
    put32(data, boot);
    data[4] = reset_reason;
}

/* 0..2 second, 3 phase | monitoring << 3 | level << 4, 4 face %, 5 closed % of the pictures with eyes, 6 mean p %,
 * 7 highest p(yawn) %, 8 eye distance px, 9 eye x / 2, 10 eye y, 11 away % of the pictures with a face, 12 pictures,
 * 13 yaw x 100 as int8. 255: not read (4..7, 11) */
static void second_record(const trip_second_t *s, uint8_t data[TRIP_DATA])
{
    put24(data, s->t);
    data[3] = (uint8_t)((s->last.phase & 7U) | (s->last.monitoring ? 8U : 0U) | (uint32_t)(s->last.level & 3U) << 4);
    data[4] = percent(s->face, s->frames);
    data[5] = percent(s->closed, s->eyes);
    data[6] = s->eyes ? byte_of(100.0f * s->p_sum / (float)s->eyes) : NONE;
    data[7] = s->yawn_max >= 0.0f ? byte_of(100.0f * s->yawn_max) : NONE;
    data[8] = s->face ? byte_of(s->last.d) : 0U;
    data[9] = s->face ? byte_of(0.5f * s->last.cx) : 0U;
    data[10] = s->face ? byte_of(s->last.cy) : 0U;
    data[11] = percent(s->away, s->face);
    data[12] = (uint8_t)(s->frames < 255U ? s->frames : 255U);
    const float y = 100.0f * s->last.yaw;
    data[13] = s->face ? (uint8_t)(int8_t)(y > 127.0f ? 127.0f : (y < -127.0f ? -127.0f : y)) : 0U;
}

bool trip_second_frame(trip_second_t *s, uint64_t at_ms, const trip_frame_t *f, uint8_t data[TRIP_DATA])
{
    const uint32_t t = (uint32_t)(at_ms / 1000U);
    const bool full = s->running && t != s->t;
    if (full) second_record(s, data);
    if (full || !s->running) {
        memset(s, 0, sizeof *s);
        s->running = true;
        s->t = t;
        s->yawn_max = -1.0f;
    }
    s->frames++;
    s->last.phase = f->phase;
    s->last.level = f->level;
    s->last.monitoring = f->monitoring;
    if (f->face) {
        s->face++;
        s->away += f->away;
        s->last.d = f->d;
        s->last.cx = f->cx;
        s->last.cy = f->cy;
        s->last.yaw = f->yaw;
        if (f->p_yawn > s->yawn_max) s->yawn_max = f->p_yawn;
    }
    if (f->face && f->eyes) {
        s->eyes++;
        s->closed += f->closed;
        s->p_sum += f->p;
    }
    return full;
}
