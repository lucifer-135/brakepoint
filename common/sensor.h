/* Sensor readings sent from the simulated train to the supervisor. */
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

#endif
