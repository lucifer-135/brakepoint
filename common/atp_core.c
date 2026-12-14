#include "atp_core.h"

#include <math.h>
#include <string.h>

#define STANDSTILL_MPS 0.1

void atp_core_init(atp_core_t *c, const track_t *t, atp_mode_t mode, atp_params_t p)
{
    memset(c, 0, sizeof(*c));
    c->p = p;
    c->track = t;
    c->mode = mode;
}

void atp_core_note_missed_cycle(atp_core_t *c)
{
    c->missed_cycles++;
}

void atp_core_note_cycle_ok(atp_core_t *c)
{
    c->missed_cycles = 0;
}

int atp_core_request_reset(atp_core_t *c, double v_mps)
{
    if (!c->latched || v_mps >= STANDSTILL_MPS) {
        return -1;
    }
    c->latched = 0;
    c->latched_faults = 0;
    c->disagree_cycles = 0;
    c->missed_cycles = 0;
    c->sbi_active = 0;
    return 0;
}

int atp_core_request_restart(atp_core_t *c, atp_mode_t mode)
{
    if (!c->have_reading) {
        return -1;
    }
    /* Written so that a NaN speed reads as moving. */
    int standstill = c->last.tacho_mps < STANDSTILL_MPS && c->last.radar_mps < STANDSTILL_MPS;
    int new_run = c->last.seq <= ATP_NEW_RUN_MAX_SEQ;
    if (!standstill && !new_run) {
        return -1;
    }
    atp_core_init(c, c->track, mode, c->p);
    return 0;
}

/* NaN compares false, so a broken channel would slip past the disagreement
 * and sequence checks below; a speed sensor never reads below zero. */
static int speed_valid(double v_mps)
{
    return isfinite(v_mps) && v_mps >= 0.0;
}

static uint32_t check_inputs(atp_core_t *c, const sensor_reading_t *r, int have_new, uint64_t now_ns)
{
    uint32_t faults = 0;

    /* A gap of more than three periods means this process was not running
     * (QEMU paused, starved): the state it would act on is too old. */
    if (c->last_step_ns != 0 && now_ns - c->last_step_ns > ATP_MAX_MISSED * ATP_PERIOD_NS) {
        faults |= FAULT_DEADLINE;
    }
    if (c->missed_cycles >= ATP_MAX_MISSED) {
        faults |= FAULT_DEADLINE;
    }
    c->last_step_ns = now_ns;

    if (have_new) {
        if (!speed_valid(r->tacho_mps) || !speed_valid(r->radar_mps)) {
            faults |= FAULT_DISAGREE;
        }
        if (!isfinite(r->odo_m)) {
            faults |= FAULT_SEQ;
        }
        if (c->have_reading && (r->seq <= c->last.seq || r->odo_m < c->last.odo_m - 0.01)) {
            faults |= FAULT_SEQ;
        }
        c->last = *r;
        c->have_reading = 1;

        if (fabs(r->tacho_mps - r->radar_mps) > ATP_DISAGREE_MPS) {
            c->disagree_cycles++;
        } else {
            c->disagree_cycles = 0;
        }
        if (c->disagree_cycles > ATP_DISAGREE_CYCLES) {
            faults |= FAULT_DISAGREE;
        }
    }
    if (c->have_reading && now_ns - c->last.t_ns > ATP_MAX_SAMPLE_AGE_NS) {
        faults |= FAULT_STALE;
    }
    return faults;
}

/* Lowest gradient between two positions: the conservative choice. */
static double min_gradient(const track_t *t, double from_m, double to_m)
{
    double g = 1e9;
    for (int i = 0; i < t->nseg; i++) {
        const segment_t *s = &t->seg[i];
        if (s->end_m > from_m && s->start_m < to_m && s->gradient_permille < g) {
            g = s->gradient_permille;
        }
    }
    return g == 1e9 ? 0.0 : g;
}

static sup_level_t supervise_continuous(atp_core_t *c, atp_output_t *out)
{
    const segment_t *seg = track_segment_at(c->track, out->pos_m);
    if (seg == NULL) {
        out->fault_flags |= FAULT_TRACK_END;
        return LVL_EBI;
    }
    sup_level_t level = supervise_ceiling(out->v_true, seg->limit_mps);
    out->v_permitted = seg->limit_mps;
    out->v_target = seg->limit_mps;
    out->dist_to_target = 0.0;
    out->d_ebi = 0.0;

    target_t tg[TRACK_MAX_SEG + 1];
    int n = track_targets(c->track, out->pos_m, ATP_HORIZON_M, tg, TRACK_MAX_SEG + 1);
    for (int i = 0; i < n; i++) {
        double dist = tg[i].pos_m - out->pos_m;
        double a = a_safe_at(c->p.a_brake_safe, min_gradient(c->track, out->pos_m, tg[i].pos_m));
        target_sup_t s = supervise_target(&c->p, out->v_true, dist, tg[i].v_mps, a);
        level = guard_join(level, s.level);
        if (s.v_permitted < out->v_permitted) {
            out->v_permitted = s.v_permitted;
            out->v_target = tg[i].v_mps;
            out->dist_to_target = dist;
            out->d_ebi = s.d_ebi;
        }
    }
    return level;
}

/* ASFA-style: compare speed with a balise's limit only when passing it. */
static sup_level_t supervise_legacy(atp_core_t *c, atp_output_t *out)
{
    sup_level_t level = LVL_NORMAL;
    const segment_t *seg = track_segment_at(c->track, out->pos_m);
    out->v_permitted = seg != NULL ? seg->limit_mps : 0.0;
    out->v_target = out->v_permitted;

    while (c->next_balise < c->track->nbal && c->track->bal[c->next_balise].pos_m <= out->pos_m) {
        if (out->v_used > c->track->bal[c->next_balise].check_limit_mps) {
            level = LVL_EBI;
        }
        c->next_balise++;
    }
    if (seg == NULL) {
        out->fault_flags |= FAULT_TRACK_END;
        level = LVL_EBI;
    }
    return level;
}

void atp_core_step(atp_core_t *c, const sensor_reading_t *r, int have_new, uint64_t now_ns,
                   const ai_advice_t *adv, int ai_enabled, atp_output_t *out)
{
    memset(out, 0, sizeof(*out));
    out->fault_flags = check_inputs(c, r, have_new, now_ns);

    if (!c->have_reading) {
        /* Nothing measured yet: hold the train, but this is not a fault. */
        out->brake = BRAKE_EMERGENCY;
        out->level = LVL_EBI;
        out->e_final = c->p.e_base;
        return;
    }

    out->v_used = fmax(c->last.tacho_mps, c->last.radar_mps);
    double age_s = (double)(now_ns - c->last.t_ns) / 1e9;
    out->pos_m = c->last.odo_m + out->v_used * (age_s > 0.0 ? age_s : 0.0);
    out->e_final = guard_speed_error(c->p.e_base, adv, now_ns, ai_enabled, &c->gs);
    out->v_true = v_worst(out->v_used, out->e_final, c->p.v_abs_err_mps);

    out->level = c->mode == MODE_LEGACY ? supervise_legacy(c, out) : supervise_continuous(c, out);

    if (out->fault_flags != 0 || out->level == LVL_EBI) {
        c->latched = 1;
        c->latched_faults |= out->fault_flags;
    }
    if (out->level == LVL_SBI) {
        c->sbi_active = 1;
    } else if (out->level < LVL_OVERSPEED) {
        c->sbi_active = 0; /* released once below the permitted speed */
    }

    if (c->latched) {
        out->brake = BRAKE_EMERGENCY;
    } else if (c->sbi_active) {
        out->brake = BRAKE_SERVICE;
    } else {
        out->brake = BRAKE_NONE;
    }
    out->latched = c->latched;
    out->latched_faults = c->latched_faults;
}
