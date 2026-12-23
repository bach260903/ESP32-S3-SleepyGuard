/* Feature 011 (D-034): random drives through the real main/detect_service.c and everything behind it, with the fakes of
 * test_detect_service.c. A driver gets in and moves about, blinks, shifts in the seat, looks into the mirror and down at a
 * phone, falls asleep for 7.5 to 14 s now and then, sometimes with the head sinking; the light changes, so his open eyes read
 * differently. Does every sleep sound, and do open eyes ever? Not part of run_tests: a tool for changes of the rules.
 *
 * From tests/host (one line):
 *   gcc -std=gnu11 -O2 -Wall -Wextra -Ifakes -I../../main -I../../components/{trip_log,board_io,face_eye,alert_logic,
 *       eye_decision,eye_calib,posture_gate,drowsy_monitor,yawn_detect}/include sim_drives.c ../../components/{alert_logic/
 *       alert_logic,eye_decision/eye_decision,eye_calib/eye_calib,eye_calib/eye_auto,posture_gate/posture_gate,drowsy_monitor/
 *       drowsy_monitor,yawn_detect/yawn_detect}.c -lm -o sim_drives
 *   ./sim_drives <hours> <seed> <closed eyes read at least> <open eyes read at most>     500 h take about 25 s */
#include "../../main/detect_service.c" /* its static state is printed below */

#define main unit_tests
#include "test_detect_service.c"
#undef main

#include <math.h>
#include <stdlib.h>

static double u(void)
{
    return rand() / (RAND_MAX + 1.0);
}

static double between(double a, double b)
{
    return a + (b - a) * u();
}

static double gauss(void)
{
    double s = 0.0;
    for (int i = 0; i < 12; i++) s += u();
    return s - 6.0;
}

typedef struct {
    double open, closed, noise, dx, dy;
} driver_t;

static uint64_t s_blink_ms;

static void picture(const driver_t *d, bool closed, double more, double down, double yaw)
{
    if (!closed && s_now > s_blink_ms + 220U) s_blink_ms = s_now + (uint64_t)between(2500, 6500);
    double p = d->open + more + d->noise * gauss();
    if (closed || s_now >= s_blink_ms) p = d->closed + 0.03 * gauss();
    p = p < 0.0 ? 0.0 : (p > 1.0 ? 1.0 : p);
    s_yaw = (float)yaw;
    frame((pic_t){false, true, (float)p, 0.0f, (float)(d->dx + 0.05 * gauss()), (float)(d->dy + down + 0.05 * gauss())});
}

int main(int argc, char **argv)
{
    const int hours = argc > 1 ? atoi(argv[1]) : 50;
    const double closed_min = argc > 3 ? atof(argv[3]) : 0.88, open_max = argc > 4 ? atof(argv[4]) : 0.45;
    long sleeps = 0, missed = 0, late = 0, open_alarms = 0, looks = 0, look_alarms = 0;
    double worst = 0.0, sum = 0.0;
    srand(argc > 2 ? (unsigned)atoi(argv[2]) : 1U);
    for (int h = 0; h < hours; h++) {
        boot();
        driver_t d = {between(0.02, open_max), between(closed_min, 0.98), between(0.02, 0.08), 0.0, 0.0};
        const uint64_t end = s_now + 3600000U, seated = s_now + (uint64_t)between(0, 9000);
        s_blink_ms = s_now + 3000U;
        while (s_now < seated) {
            d.dx = between(-1.5, 1.5);
            d.dy = between(-0.5, 1.0);
            for (int i = 0; i < 15; i++) picture(&d, false, 0.0, 0.0, 0.0);
        }
        d.dx = d.dy = 0.0;
        uint64_t light = s_now + (uint64_t)between(200000, 900000), shift = s_now + (uint64_t)between(60000, 600000);
        uint64_t next = s_now + (uint64_t)between(30000, 200000);
        while (s_now < end) {
            if (s_now >= light) {
                d.open = between(0.02, open_max);
                light = s_now + (uint64_t)between(200000, 1200000);
            }
            if (s_now >= shift) {
                d.dx += between(-0.9, 0.9);
                d.dy += between(-0.5, 0.5);
                if (fabs(d.dx) > 1.5) d.dx = 0.0;
                if (fabs(d.dy) > 0.9) d.dy = 0.0;
                shift = s_now + (uint64_t)between(60000, 900000);
            }
            const int before = s_alarms;
            if (s_now < next || !s_trip) {
                picture(&d, false, 0.0, 0.0, 0.0);
                open_alarms += s_alarms > before;
                continue;
            }
            const uint64_t t0 = s_now;
            const double what = u();
            if (what < 0.5) { /* asleep */
                const uint64_t len = (uint64_t)between(7500, 14000);
                const double sinks = u() < 0.4 ? between(0.0, 1.2) : 0.0;
                double at = -1.0;
                while (s_now < t0 + len) {
                    picture(&d, true, 0.0, s_now - t0 > 1200U ? sinks : 0.0, 0.0);
                    if (at < 0.0 && s_al.phase == ALERT_PHASE_ALARM) at = (double)(s_now - t0) / 1000.0;
                }
                sleeps++;
                if (at < 0.0) {
                    missed++;
                    printf("missed: open %.2f closed %.2f threshold %.2f\n", d.open, d.closed, (double)s_auto.thr);
                } else {
                    sum += at;
                    worst = at > worst ? at : worst;
                    late += at > 6.7;
                }
            } else if (what < 0.75) { /* a look at the phone */
                const uint64_t len = (uint64_t)between(1000, 4500);
                while (s_now < t0 + len) picture(&d, true, 0.0, 1.3, 0.0);
                looks++;
                look_alarms += s_alarms > before;
            } else { /* mirror: behind glasses the eyes read higher there */
                const uint64_t len = (uint64_t)between(800, 3500);
                const double side = u() < 0.5 ? -0.45 : 0.45;
                while (s_now < t0 + len) picture(&d, false, 0.25, 0.0, side);
                open_alarms += s_alarms > before;
            }
            for (int i = 0; i < 40; i++) picture(&d, false, 0.0, 0.0, 0.0);
            next = s_now + (uint64_t)between(20000, 240000);
        }
    }
    printf("%d h, closed eyes read %.2f or more, open eyes %.2f or less: %ld sleeps, missed %ld, alarm after %.1f s in the mean, "
           "%.1f s at worst, later than 6.7 s %ld | alarms with open eyes %ld | %ld looks at the phone, %ld alarmed\n",
           hours, closed_min, open_max, sleeps, missed, sleeps > missed ? sum / (double)(sleeps - missed) : 0.0, worst, late,
           open_alarms, looks, look_alarms);
    return missed ? 1 : 0;
}
