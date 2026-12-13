/* State of the brake output stage behind /dev/brake, kept free of QNX
 * calls so the dead-man rule can be unit-tested on the host. */
#ifndef BRAKE_LOGIC_H
#define BRAKE_LOGIC_H

#include <stdint.h>

#include "atp_types.h"

#define BRAKE_DEADMAN_NS (50ull * 1000000ull)

typedef struct {
    uint32_t seq;
    uint32_t level; /* brake_level_t */
} brake_cmd_t;

typedef struct {
    uint32_t applied; /* brake_level_t actually applied */
    uint32_t latched; /* emergency held by the dead-man until reset */
    uint32_t deadman_trips;
    uint32_t last_cmd_age_ms;
} brake_state_t;

typedef struct {
    uint64_t last_cmd_ns;
    uint32_t commanded;
    uint32_t deadman_trips;
    int armed;   /* a command has arrived since start or reset */
    int latched;
} brake_logic_t;

void brake_logic_init(brake_logic_t *b, uint64_t now_ns);

/* A command from the supervisor. Unknown levels are treated as emergency. */
void brake_logic_on_cmd(brake_logic_t *b, uint32_t level, uint64_t now_ns);

/* Called every 10 ms. Once armed, no command for more than 50 ms latches
 * the emergency brake: the supervisor is stopped, hung or starved. */
void brake_logic_on_tick(brake_logic_t *b, uint64_t now_ns);

/* Releases a dead-man latch. Returns -1 if nothing was latched. The brake
 * stays applied until the supervisor sends its next command. */
int brake_logic_reset(brake_logic_t *b);

brake_state_t brake_logic_state(const brake_logic_t *b, uint64_t now_ns);

#endif
