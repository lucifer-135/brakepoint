/* ETCS-style speed and distance supervision, loosely following ERA's
 * description of SUBSET-026 section 3.13 braking curves. Not compliant with
 * SUBSET-026 and not certified: a simplified, explainable model.
 *
 * All values in SI units: metres, m/s, m/s^2, seconds. */
#ifndef BRAKING_H
#define BRAKING_H

typedef struct {
    double a_brake_safe;  /* guaranteed emergency deceleration, m/s^2 */
    double t_be;          /* emergency brake build-up time, s */
    double t_sbi;         /* service brake intervention, s before EBI */
    double t_w;           /* warning, s before EBI */
    double t_p;           /* permitted speed, s before EBI */
    double t_i;           /* indication, s before EBI */
    double v_abs_err_mps; /* absolute speed-measurement error */
    double e_base;        /* relative speed-measurement error (fraction) */
} atp_params_t;

/* Supervision levels, ordered from least to most restrictive. */
typedef enum {
    LVL_NORMAL = 0,
    LVL_INDICATION,
    LVL_OVERSPEED, /* above the permitted speed */
    LVL_WARNING,
    LVL_SBI,       /* service brake intervention */
    LVL_EBI        /* emergency brake intervention */
} sup_level_t;

typedef struct {
    sup_level_t level;
    /* Distance before the target at which each limit is reached. */
    double d_ebi, d_sbi, d_w, d_p, d_i;
    double v_permitted; /* highest speed allowed at the current distance */
} target_sup_t;

atp_params_t atp_params_default(void);

/* Worst-case true speed for a measured speed and its uncertainty. */
double v_worst(double v_meas, double e, double v_abs_err);

/* Safe deceleration including the track gradient (uphill helps braking). */
double a_safe_at(double a_brake_safe, double gradient_permille);

/* Distance needed to slow from v to v_target at a_safe (0 if already slower). */
double braking_distance(double v, double v_target, double a_safe);

/* Supervise one target ahead at dist_to_target metres. */
target_sup_t supervise_target(const atp_params_t *p, double v_true, double dist_to_target,
                              double v_target, double a_safe);

/* Highest speed from which the train can still keep the permitted-speed
 * margin before the target. */
double permitted_speed(const atp_params_t *p, double dist, double v_target, double a_safe);

/* Ceiling supervision inside a segment with limit v_limit. */
sup_level_t supervise_ceiling(double v_true, double v_limit);

#endif
