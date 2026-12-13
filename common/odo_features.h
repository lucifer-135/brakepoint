/* Features for the odometry-integrity advisor, computed over the last
 * FEAT_WINDOW sensor samples (200 ms at 10 ms per sample). */
#ifndef ODO_FEATURES_H
#define ODO_FEATURES_H

#include "sensor.h"

#define NFEAT 6
#define FEAT_WINDOW 20

/* out[0] mean of (tacho - radar)
 * out[1] standard deviation of (tacho - radar)
 * out[2] largest |tacho - radar|
 * out[3] |least-squares slope of tacho - mean accelerometer|
 * out[4] variance of tacho
 * out[5] fraction of samples with |tacho - radar| > 1 m/s
 * win holds n samples, oldest first. */
void features_compute(const sensor_reading_t *win, int n, float out[NFEAT]);

#endif
