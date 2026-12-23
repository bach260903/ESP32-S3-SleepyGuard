#ifndef TRIP_LOG_H
#define TRIP_LOG_H

/* Feature 010 (D-031): the trips of this device in numbers, in a ring of flash sectors: one record a second (how much of
 * it the eyes were closed, posture, state) and one for everything that happens (alarm, yawn, calibration). Never a
 * picture. So a drive without a PC can be looked at afterwards.
 *
 * Every record is 16 bytes, written once into erased flash, its check byte last: losing the power at any moment costs at
 * most the record being written. A sector has a header with a rising number: the newest one is found
 * again at the next start. When the ring is full the oldest sector makes room.
 * Pure C, host tested; the flash is reached through trip_flash_t. Bytes are little endian, as laid down below, because
 * tools/xem_truc_tiep.html reads them too. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TRIP_SECTOR 4096U
#define TRIP_REC 16U
#define TRIP_PER_SECTOR 255U /* records after the 16 bytes of the header */
#define TRIP_DATA 14U        /* bytes of a record between its type and its check byte */

typedef enum {
    TRIP_REC_BOOT = 1,   /* u32 number of the start, u8 reason of the reset */
    TRIP_REC_SECOND = 2, /* trip_second_frame */
    TRIP_REC_EVENT = 3,  /* trip_event */
} trip_rec_type_t;

typedef struct {
    uint32_t sectors; /* 4 or more */
    bool (*read)(void *ctx, uint32_t offset, void *to, uint32_t n);
    bool (*write)(void *ctx, uint32_t offset, const void *from, uint32_t n); /* only clears bits */
    bool (*erase)(void *ctx, uint32_t offset);                              /* one sector, to 0xff */
    void *ctx;
} trip_flash_t;

typedef struct {
    trip_flash_t f;
    bool ok;         /* false: nothing is recorded (flash errors) */
    bool started;    /* there is a sector being filled */
    uint32_t sector; /* it */
    uint32_t next;   /* its first free record */
    uint32_t seq;    /* its number */
    uint32_t boot;   /* this start of the device */
    uint32_t blank;  /* erased sectors waiting behind it */
    uint32_t failed; /* flash errors in a row */
    uint32_t lost;   /* records not written */
} trip_log_t;

/* Finds the end of the log and writes a BOOT record. buf: TRIP_SECTOR bytes to work with (also below). */
bool trip_log_open(trip_log_t *t, const trip_flash_t *f, uint8_t reset_reason, uint8_t *buf);
bool trip_log_put(trip_log_t *t, trip_rec_type_t type, const uint8_t data[TRIP_DATA]);
/* Makes sure that `want` erased sectors wait behind the one being filled; erases one sector at most (slow: every task
 * waits meanwhile), so call it again while it returns true, at a time when that does no harm. */
bool trip_log_erase_ahead(trip_log_t *t, uint32_t want, uint8_t *buf);
/* Seconds that can be recorded before the next erase. */
uint32_t trip_log_room_s(const trip_log_t *t);
/* Deleting everything before now: trip_log_fresh once (goes on in a new sector), then trip_log_forget_one, which erases
 * one old sector at a time (slow, as above), until it returns false. */
bool trip_log_fresh(trip_log_t *t);
bool trip_log_forget_one(trip_log_t *t, uint8_t *buf);

/* Reading, oldest record first. New records may be written between two calls (by the same task): those of the sector
 * being filled when the reading began are seen, later ones are not. */
typedef struct {
    uint32_t newest; /* sector that was being filled at the start */
    uint32_t i;      /* sectors done */
    uint32_t rec;    /* record in the current one, 0: load it first */
    uint32_t sector;
    uint32_t boot;   /* start of the device that the last record belongs to */
} trip_reader_t;
void trip_reader_init(const trip_log_t *t, trip_reader_t *r);
/* The next good record (16 bytes inside buf), NULL at the end. */
const uint8_t *trip_reader_next(const trip_log_t *t, trip_reader_t *r, uint8_t *buf);

/* ---------------------------------------------------------------- what goes into a record */
typedef enum {
    TRIP_EV_STATE = 1,    /* a: alert phase before, b: after */
    TRIP_EV_CALIB = 2,    /* a: threshold, b: open, c: closed (x 1000), d: 0 measured; 3 the watch
                           * has started by itself, 4 the threshold follows the driver (D-034); before: 1 default, 2 from
                           * the open eyes */
    TRIP_EV_CALIB_FAIL = 3, /* a: attempt, b: open, c: closed (x 1000) */
    TRIP_EV_YAWN = 4,     /* a: ms */
    TRIP_EV_ADVICE = 5,   /* a: level, b: reasons, c: PERCLOS x 1000 */
    TRIP_EV_POSTURE = 6,  /* a: postures learned */
    TRIP_EV_BUTTON = 7,   /* a: 1 press, 2 hold */
} trip_event_t;
void trip_event(uint8_t data[TRIP_DATA], uint64_t at_ms, trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
void trip_boot(uint8_t data[TRIP_DATA], uint32_t boot, uint8_t reset_reason);

typedef struct {
    bool face, eyes; /* found, eyes read */
    bool closed;     /* state of the eye decision */
    bool away;       /* away from the driving posture, or somebody else */
    float p, p_yawn; /* p_yawn < 0: not read */
    float d, cx, cy, yaw;
    uint8_t phase, level; /* alert phase 0..7, drowsiness level 0..3 */
    bool monitoring;
} trip_frame_t;

typedef struct {
    bool running;
    uint32_t t; /* the second being added up */
    uint32_t frames, face, eyes, closed, away;
    float p_sum, yawn_max;
    trip_frame_t last; /* of the last frame, of the last one with a face for d, cx, cy, yaw */
} trip_second_t;
/* Adds one frame. The first frame of a new second returns true and gives the record of the second before. */
bool trip_second_frame(trip_second_t *s, uint64_t at_ms, const trip_frame_t *f, uint8_t data[TRIP_DATA]);

#ifdef __cplusplus
}
#endif

#endif
