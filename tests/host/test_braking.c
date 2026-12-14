#include "braking.h"
#include "check.h"

#define KMH(v) ((v) / 3.6)

static double santiago_v_true(void)
{
    return v_worst(KMH(195.0), 0.0258, KMH(2.0));
}

static void test_santiago_ebi_distance(void)
{
    atp_params_t p = atp_params_default();
    target_sup_t s = supervise_target(&p, santiago_v_true(), 5000.0, KMH(80.0), 0.7);
    CHECK_NEAR(s.d_ebi, 2037.2, 1.0);
}

static void test_ladder_order(void)
{
    atp_params_t p = atp_params_default();
    double v = santiago_v_true();
    target_sup_t s = supervise_target(&p, v, 5000.0, KMH(80.0), 0.7);
    CHECK(s.d_i > s.d_p);
    CHECK(s.d_p > s.d_w);
    CHECK(s.d_w > s.d_sbi);
    CHECK(s.d_sbi > s.d_ebi);
    CHECK_NEAR(s.d_p - s.d_ebi, 4.0 * v, 0.1);
    CHECK_NEAR(s.d_i - s.d_p, 9.0 * v, 0.1);
}

static void test_level_at_distance(void)
{
    atp_params_t p = atp_params_default();
    double v = santiago_v_true();
    CHECK(supervise_target(&p, v, 2000.0, KMH(80.0), 0.7).level == LVL_EBI);
    CHECK(supervise_target(&p, v, 2060.0, KMH(80.0), 0.7).level == LVL_SBI);
    CHECK(supervise_target(&p, v, 2120.0, KMH(80.0), 0.7).level == LVL_WARNING);
    CHECK(supervise_target(&p, v, 2200.0, KMH(80.0), 0.7).level == LVL_OVERSPEED);
    CHECK(supervise_target(&p, v, 2700.0, KMH(80.0), 0.7).level == LVL_INDICATION);
    CHECK(supervise_target(&p, v, 4000.0, KMH(80.0), 0.7).level == LVL_NORMAL);
}

static void test_below_target_speed_is_normal(void)
{
    atp_params_t p = atp_params_default();
    CHECK(supervise_target(&p, KMH(70.0), 10.0, KMH(80.0), 0.7).level == LVL_NORMAL);
}

static void test_permitted_speed_inverse(void)
{
    atp_params_t p = atp_params_default();
    double vt = KMH(80.0);
    double vp = permitted_speed(&p, 1500.0, vt, 0.7);
    CHECK_NEAR(braking_distance(vp, vt, 0.7) + vp * 6.5, 1500.0, 0.01);
}

static void test_permitted_speed_at_target_is_target(void)
{
    atp_params_t p = atp_params_default();
    /* At zero distance the permitted speed cannot exceed the target speed. */
    CHECK(permitted_speed(&p, 0.0, KMH(80.0), 0.7) <= KMH(80.0) + 1e-9);
}

static void test_ceiling(void)
{
    CHECK(supervise_ceiling(KMH(83.0), KMH(80.0)) == LVL_NORMAL);
    CHECK(supervise_ceiling(KMH(84.5), KMH(80.0)) == LVL_WARNING);
    CHECK(supervise_ceiling(KMH(86.0), KMH(80.0)) == LVL_SBI);
    CHECK(supervise_ceiling(KMH(88.0), KMH(80.0)) == LVL_EBI);
    /* Above 210 km/h the emergency margin is 15 km/h. */
    CHECK(supervise_ceiling(KMH(232.0), KMH(220.0)) == LVL_SBI);
    CHECK(supervise_ceiling(KMH(236.0), KMH(220.0)) == LVL_EBI);
}

static void test_gradient(void)
{
    CHECK_NEAR(a_safe_at(0.7, -10.0), 0.6019, 1e-4);
    CHECK_NEAR(a_safe_at(0.7, 10.0), 0.7981, 1e-4);
}

static void test_no_safe_deceleration_is_ebi(void)
{
    atp_params_t p = atp_params_default();
    /* Without a positive safe deceleration no braking curve exists, so a
     * target ahead cannot be supervised: the only safe answer is EBI. */
    CHECK(supervise_target(&p, 100.0 / 3.6, 3000.0, 80.0 / 3.6, 0.0).level == LVL_EBI);
    CHECK(supervise_target(&p, 100.0 / 3.6, 3000.0, 80.0 / 3.6, -0.1).level == LVL_EBI);
}

static void test_target_limits_capped_at_target_ceiling(void)
{
    atp_params_t p = atp_params_default();
    /* 81 km/h worst case 50 m before an 80 km/h target: over the target
     * speed but inside its ceiling margins (same rule as test_ceiling:
     * below +4 km/h is NORMAL), so no warning and no brake. */
    target_sup_t s = supervise_target(&p, 81.0 / 3.6, 50.0, 80.0 / 3.6, 0.7);
    CHECK(s.level == LVL_NORMAL);
    s = supervise_target(&p, 86.0 / 3.6, 50.0, 80.0 / 3.6, 0.7);
    CHECK(s.level == LVL_SBI);
    s = supervise_target(&p, 88.0 / 3.6, 50.0, 80.0 / 3.6, 0.7);
    CHECK(s.level == LVL_EBI);
}

int main(void)
{
    RUN(test_santiago_ebi_distance);
    RUN(test_ladder_order);
    RUN(test_level_at_distance);
    RUN(test_below_target_speed_is_normal);
    RUN(test_permitted_speed_inverse);
    RUN(test_permitted_speed_at_target_is_target);
    RUN(test_ceiling);
    RUN(test_gradient);
    RUN(test_target_limits_capped_at_target_ceiling);
    RUN(test_no_safe_deceleration_is_ebi);
    return CHECK_DONE();
}
