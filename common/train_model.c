#include "train_model.h"

#include <string.h>

#define GRAVITY 9.81

void train_init(train_t *t, const track_t *trk)
{
    memset(t, 0, sizeof(*t));
    t->pos_m = trk->driver.start_m;
    t->v_mps = trk->driver.start_mps;
}

static double lowest_limit_ahead(const track_t *trk, double pos_m, double ahead_m)
{
    double lowest = 1e9;
    for (int i = 0; i < trk->nseg; i++) {
        const segment_t *s = &trk->seg[i];
        if (s->end_m > pos_m && s->start_m < pos_m + ahead_m && s->limit_mps < lowest) {
            lowest = s->limit_mps;
        }
    }
    return lowest;
}

int driver_wants_brake(const track_t *trk, const train_t *t)
{
    if (t->pos_m < trk->driver.brake_at_m) {
        return 0;
    }
    /* Stop at the end of the line, planning with a gentle deceleration. */
    double to_end = trk->end_m - t->pos_m;
    if (to_end <= t->v_mps * t->v_mps / (2.0 * DRIVER_PLAN_DECEL) + DRIVER_STOP_MARGIN_M) {
        return 1;
    }
    return t->v_mps > lowest_limit_ahead(trk, t->pos_m, 1000.0) - DRIVER_MARGIN_MPS;
}

/* Before the braking point the driver holds the cruise speed regardless of
 * the line limit (the human error in the scenario); after it, the driver
 * keeps 5 km/h under the segment limit. */
static double driver_target(const track_t *trk, const train_t *t)
{
    if (t->pos_m < trk->driver.brake_at_m) {
        return trk->driver.cruise_mps;
    }
    const segment_t *s = track_segment_at(trk, t->pos_m);
    double limit = s != NULL ? s->limit_mps - DRIVER_MARGIN_MPS : 0.0;
    return limit < trk->driver.cruise_mps ? limit : trk->driver.cruise_mps;
}

void train_step(train_t *t, const track_t *trk, double dt, brake_level_t applied, int driver_brake)
{
    if (t->derailed) {
        t->v_mps = 0.0;
        t->a_mps2 = 0.0;
        return;
    }
    const segment_t *seg = track_segment_at(trk, t->pos_m);
    double a;
    if (applied == BRAKE_EMERGENCY) {
        a = -TRAIN_EB_DECEL;
    } else if (applied == BRAKE_SERVICE || driver_brake) {
        a = -TRAIN_SB_DECEL;
    } else if (t->v_mps < driver_target(trk, t)) {
        a = TRAIN_TRACTION;
    } else {
        a = 0.0;
    }
    if (seg != NULL) {
        a -= GRAVITY * seg->gradient_permille / 1000.0;
    }

    t->v_mps += a * dt;
    if (t->v_mps < 0.0) {
        t->v_mps = 0.0;
        a = 0.0;
    }
    t->a_mps2 = a;
    t->pos_m += t->v_mps * dt;

    seg = track_segment_at(trk, t->pos_m);
    if (seg != NULL && seg->is_curve && t->v_mps > TRAIN_DERAIL_FACTOR * seg->limit_mps) {
        t->derailed = 1;
        t->derail_speed_mps = t->v_mps;
    }
}
