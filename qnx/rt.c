#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>

#include "rt.h"

uint64_t rt_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int rt_set_priority(int prio)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio;
    int err = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    if (err != EOK) {
        fprintf(stderr, "warning: cannot set SCHED_FIFO priority %d: %s\n", prio, strerror(err));
        return -1;
    }
    return 0;
}

int rt_periodic_pulse(int chid, int code, uint64_t period_ns, int prio)
{
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) {
        return -1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, prio, code, 0);

    timer_t timer;
    if (timer_create(CLOCK_MONOTONIC, &ev, &timer) == -1) {
        return -1;
    }
    struct itimerspec its;
    its.it_value.tv_sec = (time_t)(period_ns / 1000000000ull);
    its.it_value.tv_nsec = (long)(period_ns % 1000000000ull);
    its.it_interval = its.it_value;
    return timer_settime(timer, 0, &its, NULL);
}

int rt_answer_io(int rcvid, uint16_t type)
{
    if (type == _IO_CONNECT) {
        MsgReply(rcvid, EOK, NULL, 0);
        return 1;
    }
    if (type > _IO_BASE && type <= _IO_MAX) {
        MsgError(rcvid, ENOSYS);
        return 1;
    }
    return 0;
}
