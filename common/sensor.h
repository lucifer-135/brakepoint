/* Sensor readings sent from the simulated train to the supervisor, and the
 * sensor model (noise and injectable faults) that produces them. The model
 * is shared by the target simulator and the host training-data generator. */
#ifndef SENSOR_H
#define SENSOR_H

#include <stdint.h>

typedef struct {
    uint32_t seq;       /* increments by one per sample */
    uint64_t t_ns;      /* CLOCK_MONOTONIC time of the sample */
    double tacho_mps;   /* wheel tachometer speed */
    double radar_mps;   /* Doppler radar ground speed */
    double accel_mps2;  /* longitudinal accelerometer */
    double odo_m;       /* tachometer-based odometer */
} sensor_reading_t;

typedef enum {
    SF_NONE = 0,
    SF_TACHO_STUCK,  /* tachometer frozen at its last value */
    SF_TACHO_DRIFT,  /* tachometer scale error growing from -3 % to -10 % over 5 s */
    SF_TACHO_SPIKES, /* 2 % of samples read 5 m/s high */
    SF_WHEEL_SLIP,   /* tachometer 8 % high while not braking */
    SF_WHEEL_SLIDE,  /* tachometer 15 % low while braking */
    SF_SILENT,       /* no samples at all */
    SF_COUNT
} sensor_fault_t;

typedef struct {
    uint32_t rng;
    uint32_t seq;
    double odo_m;
    double fault_time_s;
    double stuck_mps;
    sensor_fault_t last_fault;
} sensor_state_t;

void sensor_init(sensor_state_t *s, uint32_t seed);

/* Produces one sample for a train at true speed v_true and acceleration
 * a_true. Returns 0 (and writes nothing) when the fault is SF_SILENT.
 * The caller sets out->t_ns. */
int sensor_sample(sensor_state_t *s, double v_true, double a_true, double dt, sensor_fault_t f,
                  sensor_reading_t *out);

const char *sensor_fault_name(sensor_fault_t f);
sensor_fault_t sensor_fault_from_name(const char *name); /* SF_COUNT if unknown */

#endif
