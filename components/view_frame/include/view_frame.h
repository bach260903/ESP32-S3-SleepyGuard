#ifndef VIEW_FRAME_H
#define VIEW_FRAME_H

/* Feature 008, D-027: which part of the camera's field fills the 320 x 240 picture. "Wide" is the whole
 * field; "near" is a window around the driver's face, so the eyes get more pixels (behind glasses 22 px
 * per eye crop are too few). The sensor cuts the window out, so it costs no computing time. Pure C: this
 * module only decides; the camera worker sets the sensor and drops the pictures in between. All positions
 * that leave the camera code are in wide-view pixels, whatever the view. Host tested. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float x0; /* top-left corner of the view, in wide-view pixels */
    float y0;
    float zoom; /* 1: wide */
} view_t;

typedef struct {
    float width, height; /* picture size, the same for every view (320, 240) */
    float zoom;          /* of the near view (1.6) */
    float max_eye_dist;  /* wide px: a face this close has enough pixels in the wide view (36) */
    float below_eyes;    /* the middle of a new near view is this many eye distances below the eyes (0.9) */
    float edge_side;     /* the eyes keep this distance from the side edges, in eye distances (1.4) */
    float edge_up;       /* from the upper edge (1.1) */
    float edge_down;     /* from the lower edge: mouth and chin must stay in the picture (2.0) */
    float steady;        /* moving in needs the eyes to stay within this many eye distances (0.6) */
    uint32_t settle_ms;  /* for this long (400) */
    uint32_t edge_ms;    /* too close to an edge this long: move the near view (250) */
    uint32_t lost_ms;    /* no face in the near view this long: back to wide (500) */
    uint32_t rest_ms;    /* after two near views that never found the face: stay wide this long (30000) */
    uint32_t gap_ms;     /* missed pictures up to this long do not restart the steady time (300) */
    uint32_t judge_ms;   /* a face that has waited this long for its near view is judged as it is (1500) */
    float home_dist;     /* only a face within this many eye distances of the driver's place is enlarged (2.5) */
    uint32_t recheck_ms; /* near view while the driver's place is not known: look at the whole field after this (15000) */
} view_config_t;

typedef struct {
    view_config_t config;
    view_t view;         /* the view of the pictures that are analysed now */
    uint64_t last_ms;
    uint64_t set_ms;     /* when this view was set */
    uint64_t near_ms;    /* near: since when, also across moves of the window */
    bool seen;           /* near: a face was found since it was set */
    uint64_t face_ms;    /* last picture with a face (or set_ms) */
    bool home;           /* the driver's place is known: wide px */
    float home_x, home_y, home_d;
    bool waiting;        /* wide: a face waits for its near view since wait_ms, its eyes are not judged */
    uint64_t wait_ms;
    bool steady;         /* wide: the same face since steady_ms */
    uint64_t steady_ms;
    float steady_x, steady_y;
    bool edge;           /* near: close to an edge since edge_since_ms */
    uint64_t edge_since_ms;
    uint32_t misses;     /* near views in a row that never showed the face */
    bool resting;        /* gave up on the near view until rest_until_ms */
    uint64_t rest_until_ms;
    bool held;           /* view_hold_wide */
    uint32_t moves;      /* views set since the start (for the log) */
} view_state_t;

typedef struct {
    bool set;            /* set `view` now and drop the pictures taken before it */
    view_t view;
    const char *reason;  /* "near", "edge", "lost", "close", "home", "recheck", "hold" */
    bool settled;        /* this picture's eyes may be judged: not a face that is about to be enlarged */
} view_step_t;

bool view_config_valid(const view_config_t *config);
void view_init(view_state_t *s, const view_config_t *config, uint64_t now_ms);

/* Where the driver sits, in wide px (known after the calibration). A near view is a narrow one: without this a
 * passenger's face could hold it while the driver is outside. known = false: not known (any more). */
void view_set_home(view_state_t *s, bool known, float x, float y, float d);

/* Bench: hold = true leaves the near view with the next picture and keeps the whole field, its eyes are judged as they
 * are. After hold = false a face that has been steady meanwhile is enlarged at once. */
void view_hold_wide(view_state_t *s, bool hold);

/* One analysed picture of the current view: eye midpoint and eye distance in pixels of that picture. */
view_step_t view_update(view_state_t *s, bool face, float eye_cx, float eye_cy, float eye_dist, uint64_t at_ms);

/* Positions and lengths of a picture taken with view v, in wide-view pixels. */
float view_wide_x(const view_t *v, float x);
float view_wide_y(const view_t *v, float y);
float view_wide_len(const view_t *v, float len);

#ifdef __cplusplus
}
#endif

#endif
