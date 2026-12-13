#include "brake_logic.h"
#include "check.h"
#include "status_shm.h"

#define MS(x) ((uint64_t)(x) * 1000000ull)

static void test_no_cmd_yet_holds_brake_without_trip(void)
{
    brake_logic_t b;
    brake_logic_init(&b, 0);
    brake_logic_on_tick(&b, MS(1000));
    brake_state_t s = brake_logic_state(&b, MS(1000));
    CHECK(s.applied == BRAKE_EMERGENCY);
    CHECK(s.latched == 0);
    CHECK(s.deadman_trips == 0);
}

static void test_deadman_trips_after_50ms(void)
{
    brake_logic_t b;
    brake_logic_init(&b, 0);
    brake_logic_on_cmd(&b, BRAKE_NONE, MS(1));
    brake_logic_on_tick(&b, MS(50));
    CHECK(brake_logic_state(&b, MS(50)).applied == BRAKE_NONE);
    brake_logic_on_tick(&b, MS(52));
    brake_state_t s = brake_logic_state(&b, MS(52));
    CHECK(s.applied == BRAKE_EMERGENCY);
    CHECK(s.latched == 1);
    CHECK(s.deadman_trips == 1);
    CHECK(s.last_cmd_age_ms == 51);
}

static void test_cmd_keeps_alive(void)
{
    brake_logic_t b;
    brake_logic_init(&b, 0);
    for (int t = 10; t <= 1000; t += 10) {
        brake_logic_on_cmd(&b, BRAKE_NONE, MS(t));
        brake_logic_on_tick(&b, MS(t + 5));
    }
    brake_state_t s = brake_logic_state(&b, MS(1005));
    CHECK(s.applied == BRAKE_NONE);
    CHECK(s.deadman_trips == 0);
}

static void test_latched_until_reset(void)
{
    brake_logic_t b;
    brake_logic_init(&b, 0);
    brake_logic_on_cmd(&b, BRAKE_NONE, MS(1));
    brake_logic_on_tick(&b, MS(100));
    brake_logic_on_cmd(&b, BRAKE_NONE, MS(110));
    CHECK(brake_logic_state(&b, MS(110)).applied == BRAKE_EMERGENCY);
    CHECK(brake_logic_reset(&b) == 0);
    CHECK(brake_logic_reset(&b) == -1); /* nothing latched any more */
    brake_logic_on_cmd(&b, BRAKE_SERVICE, MS(120));
    brake_state_t s = brake_logic_state(&b, MS(120));
    CHECK(s.applied == BRAKE_SERVICE);
    CHECK(s.latched == 0);
    CHECK(s.deadman_trips == 1);
}

static void test_invalid_level_means_emergency(void)
{
    brake_logic_t b;
    brake_logic_init(&b, 0);
    brake_logic_on_cmd(&b, 7u, MS(1));
    CHECK(brake_logic_state(&b, MS(1)).applied == BRAKE_EMERGENCY);
}

static void test_status_publish_snapshot_roundtrip(void)
{
    static atp_status_t shared, copy;
    atp_status_t src = {0};
    src.cycles = 42;
    src.pos_m = 1234.5;
    status_publish(&shared, &src);
    CHECK(status_snapshot(&shared, &copy) == 0);
    CHECK(copy.cycles == 42);
    CHECK_NEAR(copy.pos_m, 1234.5, 1e-9);
    CHECK(copy.gen == 2);
}

int main(void)
{
    RUN(test_no_cmd_yet_holds_brake_without_trip);
    RUN(test_deadman_trips_after_50ms);
    RUN(test_cmd_keeps_alive);
    RUN(test_latched_until_reset);
    RUN(test_invalid_level_means_emergency);
    RUN(test_status_publish_snapshot_roundtrip);
    return CHECK_DONE();
}
