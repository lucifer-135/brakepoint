/* Small QNX helpers shared by the target programs. */
#ifndef RT_H
#define RT_H

#include <stdint.h>
#include <sys/neutrino.h>

#define RT_PULSE_TICK (_PULSE_CODE_MINAVAIL + 1)

uint64_t rt_now_ns(void);

/* SCHED_FIFO at prio for the calling thread. Prints a warning on failure. */
int rt_set_priority(int prio);

/* A periodic CLOCK_MONOTONIC timer that sends pulse `code` at `prio` to the
 * channel chid of this process. Returns 0 or -1 with errno. */
int rt_periodic_pulse(int chid, int code, uint64_t period_ns, int prio);

/* Answers the connect and I/O messages that reach a name_attach() channel.
 * Returns 1 if it handled the message, 0 if it is an application message. */
int rt_answer_io(int rcvid, uint16_t type);

#endif
