#include "check.h"
#include "odo_features.h"
#include "golden_mlp.h"
#include "mlp.h"

#include <math.h>

static void window(sensor_fault_t f, double v, double a, sensor_reading_t *win)
{
    sensor_state_t s;
    sensor_init(&s, 11u);
    for (int i = 0; i < 100; i++) { /* let drift and stuck faults develop */
        sensor_sample(&s, v, a, 0.01, f, &win[i % FEAT_WINDOW]);
        v += a * 0.01;
    }
}

static void test_features_clean_low_residual(void)
{
    sensor_reading_t win[FEAT_WINDOW];
    float f[NFEAT];
    window(SF_NONE, 30.0, 0.0, win);
    features_compute(win, FEAT_WINDOW, f);
    CHECK(fabsf(f[0]) < 0.1f);  /* residual mean */
    CHECK(f[2] < 0.5f);         /* residual max abs */
    CHECK(f[5] == 0.0f);        /* fraction of large residuals */
}

static void test_features_stuck_variance_zero(void)
{
    sensor_reading_t win[FEAT_WINDOW];
    float f[NFEAT];
    window(SF_TACHO_STUCK, 30.0, -1.0, win);
    features_compute(win, FEAT_WINDOW, f);
    CHECK(f[4] < 1e-6f);        /* tachometer variance */
    CHECK(f[3] > 0.5f);         /* tacho derivative disagrees with accelerometer */
}

static void test_mlp_matches_golden(void)
{
    for (int i = 0; i < GOLDEN_COUNT; i++) {
        CHECK_NEAR(mlp_forward(golden_in[i]), golden_out[i], 1e-5);
    }
}

static void test_mlp_bounded(void)
{
    float hi[NFEAT], lo[NFEAT], nan_in[NFEAT];
    for (int i = 0; i < NFEAT; i++) {
        hi[i] = 1e6f;
        lo[i] = -1e6f;
        nan_in[i] = NAN;
    }
    float a = mlp_forward(hi), b = mlp_forward(lo), c = mlp_forward(nan_in);
    CHECK(a >= 0.0f && a <= 1.0f);
    CHECK(b >= 0.0f && b <= 1.0f);
    CHECK(c == 1.0f); /* invalid input reads as "fault": the cautious answer */
}

static void test_mlp_flags_stuck_tacho(void)
{
    sensor_reading_t win[FEAT_WINDOW];
    float f[NFEAT];
    window(SF_TACHO_STUCK, 40.0, -0.8, win);
    features_compute(win, FEAT_WINDOW, f);
    CHECK(mlp_forward(f) > 0.5f);
    window(SF_NONE, 40.0, -0.8, win);
    features_compute(win, FEAT_WINDOW, f);
    CHECK(mlp_forward(f) < 0.5f);
}

static void test_weights_hash_stable(void)
{
    CHECK(mlp_weights_hash()[0] != '\0');
}

int main(void)
{
    RUN(test_features_clean_low_residual);
    RUN(test_features_stuck_variance_zero);
    RUN(test_mlp_matches_golden);
    RUN(test_mlp_bounded);
    RUN(test_mlp_flags_stuck_tacho);
    RUN(test_weights_hash_stable);
    return CHECK_DONE();
}
