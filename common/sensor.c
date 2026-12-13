#include "sensor.h"

#include <string.h>

static const char *const fault_names[SF_COUNT] = {
    "none", "tacho_stuck", "tacho_drift", "tacho_spikes", "wheel_slip", "wheel_slide", "silent",
};

void sensor_init(sensor_state_t *s, uint32_t seed)
{
    memset(s, 0, sizeof(*s));
    s->rng = seed != 0 ? seed : 1u;
}

/* xorshift32: deterministic, so every run and every test is repeatable. */
static double noise(sensor_state_t *s)
{
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return (double)x / 4294967295.0 * 2.0 - 1.0;
}

int sensor_sample(sensor_state_t *s, double v_true, double a_true, double dt, sensor_fault_t f,
                  sensor_reading_t *out)
{
    if (f != s->last_fault) {
        s->fault_time_s = 0.0;
        s->last_fault = f;
    }
    s->fault_time_s += dt;
    if (f == SF_SILENT) {
        return 0;
    }

    double tacho = v_true + 0.05 * noise(s);
    double radar = v_true + 0.1 * noise(s);
    double accel = a_true + 0.02 * noise(s);
    double spike_draw = noise(s);

    switch (f) {
    case SF_TACHO_STUCK:
        if (s->fault_time_s <= dt) {
            s->stuck_mps = tacho;
        }
        tacho = s->stuck_mps;
        break;
    case SF_TACHO_DRIFT: {
        double ramp = s->fault_time_s / 5.0 < 1.0 ? s->fault_time_s / 5.0 : 1.0;
        tacho *= 0.97 - 0.07 * ramp;
        break;
    }
    case SF_TACHO_SPIKES:
        if (spike_draw > 0.96) {
            tacho += 5.0;
        }
        break;
    case SF_WHEEL_SLIP:
        if (a_true > -0.05) {
            tacho *= 1.08;
        }
        break;
    case SF_WHEEL_SLIDE:
        if (a_true < -0.1) {
            tacho *= 0.85;
        }
        break;
    default:
        break;
    }
    if (tacho < 0.0) {
        tacho = 0.0;
    }
    if (radar < 0.0) {
        radar = 0.0;
    }

    s->odo_m += tacho * dt;
    s->seq++;
    out->seq = s->seq;
    out->t_ns = 0;
    out->tacho_mps = tacho;
    out->radar_mps = radar;
    out->accel_mps2 = accel;
    out->odo_m = s->odo_m;
    return 1;
}

const char *sensor_fault_name(sensor_fault_t f)
{
    return f < SF_COUNT ? fault_names[f] : "unknown";
}

sensor_fault_t sensor_fault_from_name(const char *name)
{
    for (int i = 0; i < SF_COUNT; i++) {
        if (strcmp(name, fault_names[i]) == 0) {
            return (sensor_fault_t)i;
        }
    }
    return SF_COUNT;
}
