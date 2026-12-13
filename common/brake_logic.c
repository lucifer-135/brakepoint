#include "brake_logic.h"

#include <string.h>

void brake_logic_init(brake_logic_t *b, uint64_t now_ns)
{
    memset(b, 0, sizeof(*b));
    b->last_cmd_ns = now_ns;
    b->commanded = BRAKE_EMERGENCY;
}

void brake_logic_on_cmd(brake_logic_t *b, uint32_t level, uint64_t now_ns)
{
    b->commanded = level <= BRAKE_EMERGENCY ? level : BRAKE_EMERGENCY;
    b->last_cmd_ns = now_ns;
    b->armed = 1;
}

void brake_logic_on_tick(brake_logic_t *b, uint64_t now_ns)
{
    if (b->armed && !b->latched && now_ns - b->last_cmd_ns > BRAKE_DEADMAN_NS) {
        b->latched = 1;
        b->deadman_trips++;
    }
}

int brake_logic_reset(brake_logic_t *b)
{
    if (!b->latched) {
        return -1;
    }
    b->latched = 0;
    b->armed = 0;
    b->commanded = BRAKE_EMERGENCY;
    return 0;
}

brake_state_t brake_logic_state(const brake_logic_t *b, uint64_t now_ns)
{
    brake_state_t s;
    s.applied = b->latched || !b->armed ? BRAKE_EMERGENCY : b->commanded;
    s.latched = (uint32_t)b->latched;
    s.deadman_trips = b->deadman_trips;
    s.last_cmd_age_ms = (uint32_t)((now_ns - b->last_cmd_ns) / 1000000ull);
    return s;
}
