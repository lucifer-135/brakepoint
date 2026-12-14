#include "atp_core.h"
#include "check.h"

#include <math.h>

#define KMH(v) ((v) / 3.6)
#define MS(x) ((uint64_t)(x) * 1000000ull)

static track_t trk;

static void setup(atp_core_t *c, atp_mode_t mode)
{
    CHECK(track_load("scenarios/santiago.trk", &trk) == 0);
    atp_core_init(c, &trk, mode, atp_params_default());
}

static sensor_reading_t reading(uint32_t seq, uint64_t t_ns, double tacho, double radar, double odo)
{
    sensor_reading_t r = {.seq = seq, .t_ns = t_ns, .tacho_mps = tacho, .radar_mps = radar,
                          .accel_mps2 = 0.0, .odo_m = odo};
    return r;
}

static atp_output_t step(atp_core_t *c, const sensor_reading_t *r, uint64_t now)
{
    atp_output_t out;
    ai_advice_t none = {0};
    atp_core_step(c, r, r != NULL, now, &none, 1, &out);
    return out;
}

static void test_normal_cruise_no_brake(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(195), KMH(195), 100.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK(o.brake == BRAKE_NONE);
    CHECK(o.level == LVL_NORMAL);
    CHECK(o.fault_flags == 0);
}

static void test_no_data_yet_brakes_unlatched(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    atp_output_t o = step(&c, NULL, MS(1000));
    CHECK(o.brake == BRAKE_EMERGENCY);
    CHECK(o.latched == 0);
}

static void test_supervised_brakes_before_curve(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(195), KMH(195), 2000.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK(o.level == LVL_EBI);
    CHECK(o.brake == BRAKE_EMERGENCY);
    CHECK(o.latched == 1);
    CHECK_NEAR(o.dist_to_target, 2000.0, 0.01);
}

static void test_stale_sample_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(100), KMH(100), 100.0);
    atp_output_t o = step(&c, &r, MS(1000));
    for (uint64_t t = 1010; t <= 1050; t += 10) {
        o = step(&c, NULL, MS(t));
        CHECK(o.fault_flags == 0);
    }
    o = step(&c, NULL, MS(1051));
    CHECK(o.fault_flags & FAULT_STALE);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_disagreement_brakes_after_5_cycles(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    atp_output_t o;
    for (uint32_t i = 1; i <= 5; i++) {
        sensor_reading_t r = reading(i, MS(1000 + 10 * i), 50.0, 60.0, 100.0 + i);
        o = step(&c, &r, MS(1000 + 10 * i));
        CHECK((o.fault_flags & FAULT_DISAGREE) == 0);
    }
    sensor_reading_t r = reading(6, MS(1060), 50.0, 60.0, 106.0);
    o = step(&c, &r, MS(1060));
    CHECK(o.fault_flags & FAULT_DISAGREE);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_seq_backwards_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r1 = reading(5, MS(1000), 10.0, 10.0, 100.0);
    sensor_reading_t r2 = reading(4, MS(1010), 10.0, 10.0, 100.1);
    step(&c, &r1, MS(1000));
    atp_output_t o = step(&c, &r2, MS(1010));
    CHECK(o.fault_flags & FAULT_SEQ);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_odo_backwards_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r1 = reading(1, MS(1000), 10.0, 10.0, 100.0);
    sensor_reading_t r2 = reading(2, MS(1010), 10.0, 10.0, 99.0);
    step(&c, &r1, MS(1000));
    atp_output_t o = step(&c, &r2, MS(1010));
    CHECK(o.fault_flags & FAULT_SEQ);
}

static void test_three_missed_cycles_brake(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), 10.0, 10.0, 100.0);
    step(&c, &r, MS(1000));
    atp_core_note_missed_cycle(&c);
    atp_core_note_missed_cycle(&c);
    r = reading(2, MS(1010), 10.0, 10.0, 100.1);
    atp_output_t o = step(&c, &r, MS(1010));
    CHECK((o.fault_flags & FAULT_DEADLINE) == 0);
    atp_core_note_missed_cycle(&c);
    r = reading(3, MS(1020), 10.0, 10.0, 100.2);
    o = step(&c, &r, MS(1020));
    CHECK(o.fault_flags & FAULT_DEADLINE);
}

static void test_time_jump_counts_as_missed(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), 10.0, 10.0, 100.0);
    step(&c, &r, MS(1000));
    r = reading(2, MS(3000), 10.0, 10.0, 120.0);
    atp_output_t o = step(&c, &r, MS(3000));
    CHECK(o.fault_flags & FAULT_DEADLINE);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void latch_by_stale(atp_core_t *c)
{
    sensor_reading_t r = reading(1, MS(1000), 10.0, 10.0, 100.0);
    step(c, &r, MS(1000));
    for (uint64_t t = 1010; t <= 1100; t += 10) {
        step(c, NULL, MS(t));
    }
}

static void test_reset_rejected_while_moving(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    latch_by_stale(&c);
    CHECK(atp_core_request_reset(&c, 10.0) == -1);
    sensor_reading_t r = reading(2, MS(1110), 10.0, 10.0, 101.0);
    atp_output_t o = step(&c, &r, MS(1110));
    CHECK(o.latched == 1);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_reset_accepted_at_standstill(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    latch_by_stale(&c);
    CHECK(atp_core_request_reset(&c, 0.0) == 0);
    sensor_reading_t r = reading(2, MS(1110), 0.0, 0.0, 101.0);
    atp_output_t o = step(&c, &r, MS(1110));
    CHECK(o.latched == 0);
    CHECK(o.brake == BRAKE_NONE);
}

static void test_legacy_ignores_curve(void)
{
    atp_core_t c;
    setup(&c, MODE_LEGACY);
    sensor_reading_t r = reading(1, MS(1000), KMH(195), KMH(195), 3990.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK(o.brake == BRAKE_NONE);
}

static void test_legacy_balise_overspeed_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_LEGACY);
    sensor_reading_t r = reading(1, MS(1000), KMH(210), KMH(210), 1499.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK(o.brake == BRAKE_NONE);
    r = reading(2, MS(1010), KMH(210), KMH(210), 1501.0);
    o = step(&c, &r, MS(1010));
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_ai_widening_moves_intervention_earlier(void)
{
    /* At 2100 m from the curve the baseline gives a warning only; with the
     * maximum widening the same reading must already be an intervention. */
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(195), KMH(195), 1900.0);
    atp_output_t base;
    ai_advice_t none = {0};
    atp_core_step(&c, &r, 1, MS(1000), &none, 1, &base);

    atp_core_t c2;
    setup(&c2, MODE_SUPERVISED);
    ai_advice_t wide = {.k = 3.0, .t_ns = MS(990), .valid = 1};
    atp_output_t widened;
    atp_core_step(&c2, &r, 1, MS(1000), &wide, 1, &widened);
    CHECK(widened.d_ebi > base.d_ebi);
    CHECK(widened.level >= base.level);
    CHECK(widened.level >= LVL_SBI);
}

static void test_restart_rejected_while_moving(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    /* Mid-run: sample 4000 of the run, emergency brake latched at speed. */
    sensor_reading_t r = reading(4000, MS(1000), KMH(195), KMH(195), 2000.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK(o.latched == 1);
    CHECK(atp_core_request_restart(&c, MODE_LEGACY) == -1);
    CHECK(c.latched == 1);
    CHECK(c.mode == MODE_SUPERVISED);
}

static void test_restart_accepted_for_new_simulator_run(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(4000, MS(1000), KMH(150), KMH(150), 2500.0);
    step(&c, &r, MS(1000));
    /* The simulator restarted its run: sequence 1, back at the start of
     * the line at the scenario's start speed. */
    r = reading(1, MS(1010), KMH(195), KMH(195), 0.0);
    atp_output_t o = step(&c, &r, MS(1010));
    CHECK(o.latched == 1);
    CHECK(atp_core_request_restart(&c, MODE_SUPERVISED) == 0);
    CHECK(c.latched == 0);
}

static void test_restart_accepted_at_standstill(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(5, MS(1000), 0.0, 0.0, 100.0);
    step(&c, &r, MS(1000));
    /* A restarted simulator starts its sequence again, which latches a
     * sequence fault; the new run must clear it. */
    r = reading(1, MS(1010), 0.0, 0.0, 0.0);
    atp_output_t o = step(&c, &r, MS(1010));
    CHECK(o.latched == 1);
    CHECK(atp_core_request_restart(&c, MODE_LEGACY) == 0);
    CHECK(c.latched == 0);
    CHECK(c.mode == MODE_LEGACY);
    CHECK(c.have_reading == 0);
}

static void test_restart_rejected_before_first_sample(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    CHECK(atp_core_request_restart(&c, MODE_LEGACY) == -1);
    CHECK(c.mode == MODE_SUPERVISED);
}

static void test_nan_radar_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(100), NAN, 100.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK((o.latched_faults & FAULT_DISAGREE) != 0);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_negative_tacho_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), -1.0, 0.0, 100.0);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK((o.latched_faults & FAULT_DISAGREE) != 0);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

static void test_nan_odo_brakes(void)
{
    atp_core_t c;
    setup(&c, MODE_SUPERVISED);
    sensor_reading_t r = reading(1, MS(1000), KMH(100), KMH(100), NAN);
    atp_output_t o = step(&c, &r, MS(1000));
    CHECK((o.latched_faults & FAULT_SEQ) != 0);
    CHECK(o.brake == BRAKE_EMERGENCY);
}

int main(void)
{
    RUN(test_restart_rejected_while_moving);
    RUN(test_restart_accepted_for_new_simulator_run);
    RUN(test_restart_accepted_at_standstill);
    RUN(test_restart_rejected_before_first_sample);
    RUN(test_nan_radar_brakes);
    RUN(test_negative_tacho_brakes);
    RUN(test_nan_odo_brakes);
    RUN(test_normal_cruise_no_brake);
    RUN(test_no_data_yet_brakes_unlatched);
    RUN(test_supervised_brakes_before_curve);
    RUN(test_stale_sample_brakes);
    RUN(test_disagreement_brakes_after_5_cycles);
    RUN(test_seq_backwards_brakes);
    RUN(test_odo_backwards_brakes);
    RUN(test_three_missed_cycles_brake);
    RUN(test_time_jump_counts_as_missed);
    RUN(test_reset_rejected_while_moving);
    RUN(test_reset_accepted_at_standstill);
    RUN(test_legacy_ignores_curve);
    RUN(test_legacy_balise_overspeed_brakes);
    RUN(test_ai_widening_moves_intervention_earlier);
    return CHECK_DONE();
}
