#include "check.h"
#include "sensor.h"

static void test_sensor_deterministic(void)
{
    sensor_state_t a, b;
    sensor_reading_t ra, rb;
    sensor_init(&a, 7u);
    sensor_init(&b, 7u);
    for (int i = 0; i < 100; i++) {
        sensor_sample(&a, 30.0, 0.0, 0.01, SF_NONE, &ra);
        sensor_sample(&b, 30.0, 0.0, 0.01, SF_NONE, &rb);
    }
    CHECK(ra.tacho_mps == rb.tacho_mps);
    CHECK(ra.radar_mps == rb.radar_mps);
    CHECK(ra.seq == 100);
}

static void test_clean_sensors_close_to_truth(void)
{
    sensor_state_t s;
    sensor_reading_t r;
    sensor_init(&s, 1u);
    sensor_sample(&s, 30.0, 0.0, 0.01, SF_NONE, &r);
    CHECK_NEAR(r.tacho_mps, 30.0, 0.05);
    CHECK_NEAR(r.radar_mps, 30.0, 0.1);
}

static void test_stuck_tacho_constant(void)
{
    sensor_state_t s;
    sensor_reading_t r1, r2;
    sensor_init(&s, 3u);
    sensor_sample(&s, 30.0, -1.0, 0.01, SF_TACHO_STUCK, &r1);
    for (int i = 0; i < 50; i++) {
        sensor_sample(&s, 30.0 - 0.01 * i, -1.0, 0.01, SF_TACHO_STUCK, &r2);
    }
    CHECK(r1.tacho_mps == r2.tacho_mps);
    CHECK(r2.radar_mps < r1.radar_mps);
}

static void test_slide_under_reads_when_braking(void)
{
    sensor_state_t s;
    sensor_reading_t r;
    sensor_init(&s, 5u);
    sensor_sample(&s, 40.0, -1.0, 0.01, SF_WHEEL_SLIDE, &r);
    CHECK(r.tacho_mps < 40.0 * 0.9);
}

static void test_silent_returns_no_sample(void)
{
    sensor_state_t s;
    sensor_reading_t r;
    sensor_init(&s, 5u);
    CHECK(sensor_sample(&s, 40.0, 0.0, 0.01, SF_SILENT, &r) == 0);
}

int main(void)
{
    RUN(test_sensor_deterministic);
    RUN(test_clean_sensors_close_to_truth);
    RUN(test_stuck_tacho_constant);
    RUN(test_slide_under_reads_when_braking);
    RUN(test_silent_returns_no_sample);
    return CHECK_DONE();
}
