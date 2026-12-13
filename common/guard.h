/* Tighten-only guard between the AI advisor and the supervisor.
 *
 * The advisor may ask to widen the speed-measurement uncertainty (k > 1),
 * which moves every intervention point earlier. It can never narrow it:
 * the guard returns e_base * k only for a valid, fresh k in [1, K_MAX],
 * and e_base for anything else. This is runtime assurance in the spirit of
 * Simplex: the AI sits outside the safety argument. */
#ifndef GUARD_H
#define GUARD_H

#include <stdint.h>

#include "braking.h"

#define GUARD_K_MAX 3.0
#define GUARD_MAX_AGE_NS (200ull * 1000000ull)

typedef struct {
    double k;      /* requested multiplier on the speed-error fraction */
    uint64_t t_ns; /* when the advisor produced it (CLOCK_MONOTONIC) */
    int valid;     /* 0 until the first advice arrives */
} ai_advice_t;

typedef struct {
    uint32_t applied;         /* advice that widened the margin */
    uint32_t relax_blocked;   /* requests to narrow the margin (k < 1) */
    uint32_t invalid_ignored; /* NaN, infinite, above K_MAX or from the future */
    uint32_t stale_ignored;   /* older than GUARD_MAX_AGE_NS */
} guard_stats_t;

/* Returns the speed-error fraction to use; never below e_base. */
double guard_speed_error(double e_base, const ai_advice_t *adv, uint64_t now_ns, int ai_enabled,
                         guard_stats_t *st);

/* The more restrictive of two supervision levels. */
sup_level_t guard_join(sup_level_t a, sup_level_t b);

#endif
