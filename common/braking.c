#include "braking.h"

#include <math.h>

#define KMH(v) ((v) / 3.6)
#define GRAVITY 9.81

atp_params_t atp_params_default(void)
{
    /* Values from ERA's worked example (2.58 % speed error, 2.5 s build-up,
     * 4 s from Permitted to EBI, 9 s from Indication to Permitted); the
     * 0.7 m/s^2 safe deceleration is a deliberately low assumption. */
    atp_params_t p = {
        .a_brake_safe = 0.7,
        .t_be = 2.5,
        .t_sbi = 1.0,
        .t_w = 2.0,
        .t_p = 4.0,
        .t_i = 13.0,
        .v_abs_err_mps = KMH(2.0),
        .e_base = 0.0258,
    };
    return p;
}

double v_worst(double v_meas, double e, double v_abs_err)
{
    return v_meas * (1.0 + e) + v_abs_err;
}

double a_safe_at(double a_brake_safe, double gradient_permille)
{
    return a_brake_safe + GRAVITY * gradient_permille / 1000.0;
}

double braking_distance(double v, double v_target, double a_safe)
{
    if (v <= v_target) {
        return 0.0;
    }
    return (v * v - v_target * v_target) / (2.0 * a_safe);
}

target_sup_t supervise_target(const atp_params_t *p, double v_true, double dist_to_target,
                              double v_target, double a_safe)
{
    target_sup_t s;
    if (!(a_safe > 0.0)) {
        /* Without a positive safe deceleration no braking curve exists, so
         * the target cannot be supervised. The track loader rejects such
         * gradients; this is the last line of defence. */
        s.d_ebi = s.d_sbi = s.d_w = s.d_p = s.d_i = INFINITY;
        s.v_permitted = 0.0;
        s.level = LVL_EBI;
        return s;
    }
    double d_brake = braking_distance(v_true, v_target, a_safe);
    double base = d_brake + v_true * p->t_be;

    s.d_ebi = base;
    s.d_sbi = base + v_true * p->t_sbi;
    s.d_w = base + v_true * p->t_w;
    s.d_p = base + v_true * p->t_p;
    s.d_i = base + v_true * p->t_i;
    s.v_permitted = permitted_speed(p, dist_to_target, v_target, a_safe);

    if (v_true <= v_target) {
        s.level = LVL_NORMAL;
    } else if (dist_to_target <= s.d_ebi) {
        s.level = LVL_EBI;
    } else if (dist_to_target <= s.d_sbi) {
        s.level = LVL_SBI;
    } else if (dist_to_target <= s.d_w) {
        s.level = LVL_WARNING;
    } else if (dist_to_target <= s.d_p) {
        s.level = LVL_OVERSPEED;
    } else if (dist_to_target <= s.d_i) {
        s.level = LVL_INDICATION;
    } else {
        s.level = LVL_NORMAL;
    }
    /* As in ETCS, a target's limits never fall below the ceiling limits of
     * the target speed itself: a train just above the target speed, close
     * to it, gets the ceiling margins (+4/+5.5/+7.5 km/h), not a brake
     * command driven by the reaction-time distance. */
    sup_level_t cap = supervise_ceiling(v_true, v_target);
    if (s.level > cap) {
        s.level = cap;
    }
    return s;
}

double permitted_speed(const atp_params_t *p, double dist, double v_target, double a_safe)
{
    /* Solve d = (v^2 - vt^2) / (2a) + v * T for v, with T = t_be + t_p. */
    double t = p->t_be + p->t_p;
    double at = a_safe * t;
    double v = -at + sqrt(at * at + v_target * v_target + 2.0 * a_safe * (dist > 0.0 ? dist : 0.0));
    return v < v_target ? v_target : v;
}

/* ETCS ceiling margins: warning +4 km/h, service brake +5.5 km/h, emergency
 * +7.5 km/h up to 110 km/h, rising linearly to +15 km/h at 210 km/h. */
static double ebi_margin(double v_limit)
{
    double lo = KMH(110.0), hi = KMH(210.0);
    if (v_limit <= lo) {
        return KMH(7.5);
    }
    if (v_limit >= hi) {
        return KMH(15.0);
    }
    return KMH(7.5) + (v_limit - lo) / (hi - lo) * KMH(7.5);
}

sup_level_t supervise_ceiling(double v_true, double v_limit)
{
    if (v_true > v_limit + ebi_margin(v_limit)) {
        return LVL_EBI;
    }
    if (v_true > v_limit + KMH(5.5)) {
        return LVL_SBI;
    }
    if (v_true > v_limit + KMH(4.0)) {
        return LVL_WARNING;
    }
    return LVL_NORMAL;
}
