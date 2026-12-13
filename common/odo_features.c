#include "odo_features.h"

#include <math.h>

#define DEFAULT_DT_S 0.01

void features_compute(const sensor_reading_t *win, int n, float out[NFEAT])
{
    double sum_r = 0.0, sum_r2 = 0.0, max_r = 0.0, large = 0.0;
    double sum_v = 0.0, sum_v2 = 0.0, sum_a = 0.0;
    double t[FEAT_WINDOW];

    for (int i = 0; i < NFEAT; i++) {
        out[i] = 0.0f;
    }
    if (n < 2 || n > FEAT_WINDOW) {
        return;
    }

    /* Sample times relative to the first one; synthetic windows without
     * timestamps use the nominal 10 ms spacing. */
    t[0] = 0.0;
    for (int i = 1; i < n; i++) {
        double dt = win[i].t_ns > win[i - 1].t_ns ? (double)(win[i].t_ns - win[i - 1].t_ns) / 1e9
                                                  : DEFAULT_DT_S;
        t[i] = t[i - 1] + dt;
    }

    double sum_t = 0.0;
    for (int i = 0; i < n; i++) {
        double r = win[i].tacho_mps - win[i].radar_mps;
        sum_r += r;
        sum_r2 += r * r;
        if (fabs(r) > max_r) {
            max_r = fabs(r);
        }
        if (fabs(r) > 1.0) {
            large += 1.0;
        }
        sum_v += win[i].tacho_mps;
        sum_v2 += win[i].tacho_mps * win[i].tacho_mps;
        sum_a += win[i].accel_mps2;
        sum_t += t[i];
    }

    double mean_r = sum_r / n;
    double mean_v = sum_v / n;
    double mean_t = sum_t / n;
    double var_r = sum_r2 / n - mean_r * mean_r;
    double var_v = sum_v2 / n - mean_v * mean_v;

    double cov = 0.0, var_t = 0.0;
    for (int i = 0; i < n; i++) {
        cov += (t[i] - mean_t) * (win[i].tacho_mps - mean_v);
        var_t += (t[i] - mean_t) * (t[i] - mean_t);
    }
    double slope = var_t > 0.0 ? cov / var_t : 0.0;

    out[0] = (float)mean_r;
    out[1] = (float)sqrt(var_r > 0.0 ? var_r : 0.0);
    out[2] = (float)max_r;
    out[3] = (float)fabs(slope - sum_a / n);
    out[4] = (float)(var_v > 0.0 ? var_v : 0.0);
    out[5] = (float)(large / n);
}
