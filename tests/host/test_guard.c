#include "check.h"
#include "guard.h"

#include <math.h>
#include <stdint.h>

#define MS(x) ((uint64_t)(x) * 1000000ull)

static const double E_BASE = 0.0258;

static ai_advice_t advice(double k, uint64_t t_ns)
{
    ai_advice_t a = {.k = k, .t_ns = t_ns, .valid = 1};
    return a;
}

static void test_ai_off_is_baseline(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(3.0, MS(1000));
    CHECK(guard_speed_error(E_BASE, &a, MS(1000), 0, &st) == E_BASE);
    CHECK(st.applied == 0);
}

static void test_valid_widens(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(2.0, MS(1000));
    CHECK_NEAR(guard_speed_error(E_BASE, &a, MS(1010), 1, &st), 0.0516, 1e-9);
    CHECK(st.applied == 1);
}

static void test_nan_ignored(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(NAN, MS(1000));
    CHECK(guard_speed_error(E_BASE, &a, MS(1000), 1, &st) == E_BASE);
    CHECK(st.invalid_ignored == 1);
}

static void test_above_range_ignored(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(3.5, MS(1000));
    CHECK(guard_speed_error(E_BASE, &a, MS(1000), 1, &st) == E_BASE);
    CHECK(st.invalid_ignored == 1);
}

static void test_stale_ignored(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(2.0, MS(1000));
    CHECK(guard_speed_error(E_BASE, &a, MS(1201), 1, &st) == E_BASE);
    CHECK(st.stale_ignored == 1);
}

static void test_relax_blocked_counted(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = advice(0.5, MS(1000));
    CHECK(guard_speed_error(E_BASE, &a, MS(1000), 1, &st) == E_BASE);
    CHECK(st.relax_blocked == 1);
    CHECK(st.applied == 0);
}

static void test_missing_advice_is_baseline(void)
{
    guard_stats_t st = {0};
    ai_advice_t a = {0};
    CHECK(guard_speed_error(E_BASE, &a, MS(1000), 1, &st) == E_BASE);
}

/* Property: whatever the advisor sends, the result is never below baseline. */
static void test_never_below_base(void)
{
    guard_stats_t st = {0};
    uint32_t x = 12345u;
    int below = 0;
    for (int i = 0; i < 10000; i++) {
        x = x * 1664525u + 1013904223u;
        double k;
        switch (x % 5) {
        case 0: k = NAN; break;
        case 1: k = -(double)(x % 100); break;
        case 2: k = (double)(x % 1000) / 100.0; break;
        case 3: k = INFINITY; break;
        default: k = 1.0 + (double)(x % 200) / 100.0; break;
        }
        ai_advice_t a = advice(k, MS(x % 2000));
        if (guard_speed_error(E_BASE, &a, MS(1000 + x % 500), (int)(x % 2), &st) < E_BASE) {
            below++;
        }
    }
    CHECK(below == 0);
}

static void test_join_takes_most_restrictive(void)
{
    CHECK(guard_join(LVL_WARNING, LVL_EBI) == LVL_EBI);
    CHECK(guard_join(LVL_SBI, LVL_NORMAL) == LVL_SBI);
}

int main(void)
{
    RUN(test_ai_off_is_baseline);
    RUN(test_valid_widens);
    RUN(test_nan_ignored);
    RUN(test_above_range_ignored);
    RUN(test_stale_ignored);
    RUN(test_relax_blocked_counted);
    RUN(test_missing_advice_is_baseline);
    RUN(test_never_below_base);
    RUN(test_join_takes_most_restrictive);
    return CHECK_DONE();
}
