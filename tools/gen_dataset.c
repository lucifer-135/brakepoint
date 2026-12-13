/* Generates labelled training windows for the odometry-integrity advisor
 * using the same sensor model and feature code that run on the target.
 * Output: CSV with NFEAT feature columns and a 0/1 label, on stdout.
 *
 * Label 1 means the fault is actually visible in the window: the tachometer
 * is more than 0.5 m/s away from the true speed in at least one sample.
 * A stuck tachometer at constant speed, for example, is not visible. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "odo_features.h"
#include "sensor.h"

#define WINDOWS 40000

static uint32_t rng = 20261213u;

static double uniform(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (double)rng / 4294967295.0;
}

int main(void)
{
    static const double accels[] = {0.3, 0.0, -0.6, -0.8, -1.1};
    printf("f0,f1,f2,f3,f4,f5,label\n");

    for (int w = 0; w < WINDOWS; w++) {
        sensor_fault_t fault = SF_NONE;
        if (uniform() < 0.5) {
            fault = (sensor_fault_t)(1 + (int)(uniform() * 5.0)); /* stuck .. slide */
        }
        double v = 5.0 + uniform() * 55.0;
        double a = accels[(int)(uniform() * 5.0)];
        int warmup = 20 + (int)(uniform() * 300.0);

        sensor_state_t s;
        sensor_init(&s, rng | 1u);
        sensor_reading_t win[FEAT_WINDOW];
        int visible = 0;
        for (int i = 0; i < warmup + FEAT_WINDOW; i++) {
            if (v + a * 0.01 < 0.0) {
                a = 0.0;
            }
            v += a * 0.01;
            sensor_reading_t r;
            sensor_sample(&s, v, a, 0.01, fault, &r);
            if (i >= warmup) {
                win[i - warmup] = r;
                if (fabs(r.tacho_mps - v) > 0.5) {
                    visible = 1;
                }
            }
        }
        float f[NFEAT];
        features_compute(win, FEAT_WINDOW, f);
        printf("%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%d\n", f[0], f[1], f[2], f[3], f[4], f[5], visible);
    }
    return 0;
}
