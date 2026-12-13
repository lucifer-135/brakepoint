#include "guard.h"

#include <math.h>

double guard_speed_error(double e_base, const ai_advice_t *adv, uint64_t now_ns, int ai_enabled,
                         guard_stats_t *st)
{
    if (!ai_enabled || adv == 0 || !adv->valid) {
        return e_base;
    }
    if (!isfinite(adv->k) || adv->k > GUARD_K_MAX || adv->t_ns > now_ns) {
        st->invalid_ignored++;
        return e_base;
    }
    if (now_ns - adv->t_ns > GUARD_MAX_AGE_NS) {
        st->stale_ignored++;
        return e_base;
    }
    if (adv->k < 1.0) {
        st->relax_blocked++;
        return e_base;
    }
    st->applied++;
    return e_base * adv->k;
}

sup_level_t guard_join(sup_level_t a, sup_level_t b)
{
    return a > b ? a : b;
}
