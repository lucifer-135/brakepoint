/* The supervisor's decision logic, free of any operating-system call so that
 * it can be unit-tested on the host. The QNX process in src/atp calls
 * atp_core_step() once per 10 ms cycle. */
#ifndef ATP_CORE_H
#define ATP_CORE_H

#include <stdint.h>

#include "atp_types.h"
#include "braking.h"
#include "guard.h"
#include "sensor.h"
#include "track.h"

#define ATP_PERIOD_NS (10ull * 1000000ull)
#define ATP_MAX_SAMPLE_AGE_NS (50ull * 1000000ull)
#define ATP_DISAGREE_MPS (10.0 / 3.6)
#define ATP_DISAGREE_CYCLES 5
#define ATP_MAX_MISSED 3
#define ATP_HORIZON_M 8000.0

/* Fault flags. Any of them latches the emergency brake. */
#define FAULT_STALE 1u     /* no fresh sensor sample within 50 ms */
#define FAULT_DISAGREE 2u  /* tachometer and radar disagree */
#define FAULT_DEADLINE 4u  /* the supervisor itself ran late */
#define FAULT_SEQ 8u       /* sample sequence or odometer went backwards */
#define FAULT_TRACK_END 16u

typedef struct {
    atp_params_t p;
    const track_t *track;
    atp_mode_t mode;
    sensor_reading_t last;
    int have_reading;
    uint64_t last_step_ns;
    int disagree_cycles;
    int missed_cycles;
    int latched;
    uint32_t latched_faults;
    int sbi_active;
    int next_balise;
    guard_stats_t gs;
} atp_core_t;

typedef struct {
    brake_level_t brake;
    sup_level_t level;
    double pos_m;
    double v_used;       /* measured speed used for supervision */
    double v_true;       /* worst-case speed after uncertainty */
    double v_permitted;
    double dist_to_target;
    double v_target;
    double d_ebi;        /* EBI distance for the most restrictive target */
    double e_final;      /* speed-error fraction after the AI guard */
    uint32_t fault_flags; /* faults seen in this cycle */
    uint32_t latched_faults;
    int latched;
} atp_output_t;

void atp_core_init(atp_core_t *c, const track_t *t, atp_mode_t mode, atp_params_t p);

/* r is the newest sample when have_new is non-zero. adv is the latest AI
 * advice; it can only widen the speed uncertainty (see guard.h). */
void atp_core_step(atp_core_t *c, const sensor_reading_t *r, int have_new, uint64_t now_ns,
                   const ai_advice_t *adv, int ai_enabled, atp_output_t *out);

void atp_core_note_missed_cycle(atp_core_t *c);
void atp_core_note_cycle_ok(atp_core_t *c);

/* Driver reset after an emergency brake: accepted only at standstill. */
int atp_core_request_reset(atp_core_t *c, double v_mps);

#endif
