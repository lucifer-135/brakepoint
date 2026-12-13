/* Longitudinal train dynamics and the scripted driver, used by the target
 * simulator and by the host closed-loop tests. Simplified: one mass, constant
 * brake decelerations, a fixed derailment criterion. */
#ifndef TRAIN_MODEL_H
#define TRAIN_MODEL_H

#include "atp_types.h"
#include "track.h"

#define TRAIN_EB_DECEL 1.1        /* m/s^2, emergency brake */
#define TRAIN_SB_DECEL 0.8        /* m/s^2, full service brake */
#define TRAIN_TRACTION 0.3        /* m/s^2 */
#define TRAIN_DERAIL_FACTOR 1.6   /* curve speed above 1.6 x limit derails */
#define DRIVER_MARGIN_MPS (5.0 / 3.6) /* driver keeps this far under the limit */
#define DRIVER_PLAN_DECEL 0.5         /* m/s^2 the driver plans a stop with */
#define DRIVER_STOP_MARGIN_M 50.0

typedef struct {
    double pos_m;
    double v_mps;
    double a_mps2;
    int derailed;
    double derail_speed_mps;
} train_t;

void train_init(train_t *t, const track_t *trk);

/* The driver of the scenario: after brake_at_m, brakes until 5 km/h under
 * the lowest limit in the next kilometre, and brakes to stop before the end
 * of the line. */
int driver_wants_brake(const track_t *trk, const train_t *t);

/* Advance by dt with the brake level actually applied by /dev/brake. */
void train_step(train_t *t, const track_t *trk, double dt, brake_level_t applied, int driver_brake);

#endif
