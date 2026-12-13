/* Closed loop on the host: train model + sensor model + supervisor core,
 * stepped every 10 ms, exactly as the QNX processes do on the target. */
#include "atp_core.h"
#include "check.h"
#include "train_model.h"

#define KMH(v) ((v) / 3.6)
#define DT 0.01

typedef struct {
    int derailed;
    double derail_kmh;
    double speed_at_curve_kmh; /* speed when the front reaches 4000 m, -1 if never */
    double first_intervention_m; /* -1 if none */
    double stop_m;
    int eb_latched; /* supervisor ended the run with the emergency brake latched */
} run_result_t;

static run_result_t run_santiago(atp_mode_t mode, double ai_k)
{
    track_t trk;
    run_result_t res = {.speed_at_curve_kmh = -1.0, .first_intervention_m = -1.0};
    CHECK(track_load("scenarios/santiago.trk", &trk) == 0);

    atp_core_t core;
    atp_core_init(&core, &trk, mode, atp_params_default());
    sensor_state_t sens;
    sensor_init(&sens, 42u);
    train_t train;
    train_init(&train, &trk);

    brake_level_t applied = BRAKE_NONE;
    for (int i = 1; i <= 30000 && !train.derailed; i++) {
        uint64_t now = (uint64_t)i * ATP_PERIOD_NS;
        sensor_reading_t r;
        int have = sensor_sample(&sens, train.v_mps, train.a_mps2, DT, SF_NONE, &r);
        r.t_ns = now;
        ai_advice_t adv = {.k = ai_k, .t_ns = now, .valid = ai_k > 0.0};
        atp_output_t out;
        atp_core_step(&core, &r, have, now, &adv, 1, &out);
        applied = out.brake;
        if (applied != BRAKE_NONE && res.first_intervention_m < 0.0) {
            res.first_intervention_m = train.pos_m;
        }
        double before = train.pos_m;
        train_step(&train, &trk, DT, applied, driver_wants_brake(&trk, &train));
        if (before < 4000.0 && train.pos_m >= 4000.0) {
            res.speed_at_curve_kmh = train.v_mps * 3.6;
        }
        if (train.v_mps == 0.0 && train.pos_m > 100.0) {
            break;
        }
    }
    res.derailed = train.derailed;
    res.derail_kmh = train.derail_speed_mps * 3.6;
    res.stop_m = train.pos_m;
    res.eb_latched = core.latched;
    return res;
}

static void test_santiago_legacy_derails(void)
{
    run_result_t r = run_santiago(MODE_LEGACY, 0.0);
    CHECK(r.derailed == 1);
    CHECK(r.derail_kmh > 150.0);
    printf("  legacy: derailed at %.0f km/h\n", r.derail_kmh);
}

static void test_santiago_supervised_safe(void)
{
    run_result_t r = run_santiago(MODE_SUPERVISED, 0.0);
    CHECK(r.derailed == 0);
    CHECK(r.speed_at_curve_kmh <= 80.0 + 7.5);
    CHECK(r.first_intervention_m > 0.0 && r.first_intervention_m < 2400.0);
    /* Service braking is enough: the train runs through the curve and the
     * driver stops it before the end of the line, with no emergency brake. */
    CHECK(r.eb_latched == 0);
    CHECK(r.stop_m > 4400.0 && r.stop_m < 6000.0);
    printf("  supervised: first intervention at %.0f m, %.0f km/h at the curve, stopped at %.0f m\n",
           r.first_intervention_m, r.speed_at_curve_kmh, r.stop_m);
}

static void test_ai_widening_intervenes_earlier(void)
{
    run_result_t base = run_santiago(MODE_SUPERVISED, 1.0);
    run_result_t wide = run_santiago(MODE_SUPERVISED, 3.0);
    CHECK(wide.first_intervention_m < base.first_intervention_m);
    CHECK(wide.derailed == 0);
}

int main(void)
{
    RUN(test_santiago_legacy_derails);
    RUN(test_santiago_supervised_safe);
    RUN(test_ai_widening_intervenes_earlier);
    return CHECK_DONE();
}
