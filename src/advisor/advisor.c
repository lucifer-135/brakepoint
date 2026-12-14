/* advisor: the AI odometry-integrity advisor. Every 50 ms it fetches the
 * last 200 ms of sensor samples from atp, runs the 6-8-1 MLP, and sends
 * advice k = 1 + 2p, where p is the probability of a sensor fault. atp
 * only lets k widen the speed uncertainty. This process never opens the
 * brake; it runs as root on the image without a security policy, and on
 * the secure image its type advisor_t has no brake write permission. It
 * runs at priority 12, below everything that matters for safety, and the
 * launcher restarts it if it dies. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "atp_msg.h"
#include "mlp.h"
#include "odo_features.h"
#include "rt.h"

#define ADVISOR_PRIO 12
#define ADVISOR_PERIOD_NS (50ull * 1000000ull)
#define ATP_TIMEOUT_NS (20ull * 1000000ull)

typedef union {
    struct _pulse pulse;
    uint16_t type;
    adv_inject_msg_t inject;
} adv_rx_t;

static int atp_coid = -1;
static int inject = INJ_NONE;
static int suspect; /* last p was above 0.5 */

static long send_atp(const void *msg, size_t len, void *reply, size_t rlen)
{
    if (atp_coid < 0) {
        atp_coid = name_open(ATP_NAME, 0);
        if (atp_coid < 0) {
            return -1;
        }
    }
    uint64_t timeout = ATP_TIMEOUT_NS;
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &timeout, NULL);
    long r = MsgSend(atp_coid, msg, len, reply, rlen);
    if (r == -1 && errno != ETIMEDOUT) {
        name_close(atp_coid);
        atp_coid = -1;
    }
    return r;
}

static void tick(void)
{
    get_window_msg_t req = {.type = ATP_MSG_GET_WINDOW};
    window_reply_t win;
    if (send_atp(&req, sizeof(req), &win, sizeof(win)) == -1 || win.n < FEAT_WINDOW) {
        return;
    }
    float f[NFEAT];
    features_compute(win.r, win.n, f);
    uint64_t t0 = rt_now_ns();
    float p = mlp_forward(f);
    uint64_t infer_ns = rt_now_ns() - t0;

    advice_msg_t adv;
    memset(&adv, 0, sizeof(adv));
    adv.type = ATP_MSG_ADVICE;
    adv.k = 1.0 + 2.0 * (double)p;
    if (inject == INJ_RELAX) {
        adv.k = ADV_RELAX_K;
    } else if (inject == INJ_NAN) {
        adv.k = NAN;
    }
    adv.t_ns = rt_now_ns();
    send_atp(&adv, sizeof(adv), NULL, 0);

    int now_suspect = p > 0.5f;
    if (now_suspect != suspect) {
        printf("advisor: %s (p=%.2f, k=%.2f, inference %llu us)\n",
               now_suspect ? "odometry fault suspected, widening margin" : "sensors consistent",
               (double)p, 1.0 + 2.0 * (double)p, (unsigned long long)(infer_ns / 1000ull));
        suspect = now_suspect;
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    name_attach_t *att = name_attach(NULL, ADVISOR_NAME, 0);
    if (att == NULL) {
        perror("advisor: name_attach");
        return 1;
    }
    rt_set_priority(ADVISOR_PRIO);
    if (rt_periodic_pulse(att->chid, RT_PULSE_TICK, ADVISOR_PERIOD_NS, ADVISOR_PRIO) != 0) {
        perror("advisor: timer");
        return 1;
    }
    printf("advisor: started, model %s, period 50 ms\n", mlp_weights_hash());

    for (;;) {
        adv_rx_t rx;
        int rcvid = MsgReceive(att->chid, &rx, sizeof(rx), NULL);
        if (rcvid == -1) {
            continue;
        }
        if (rcvid == 0) {
            if (rx.pulse.code == RT_PULSE_TICK) {
                tick();
            } else if (rx.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(rx.pulse.scoid);
            }
            continue;
        }
        if (rt_answer_io(rcvid, rx.type)) {
            continue;
        }
        if (rx.type == ADV_MSG_INJECT && rx.inject.mode >= INJ_NONE && rx.inject.mode <= INJ_NAN) {
            inject = rx.inject.mode;
            static const char *const names[] = {"clean", "relax", "nan"};
            printf("advisor: injection %s\n", names[inject]);
            MsgReply(rcvid, EOK, NULL, 0);
        } else {
            MsgError(rcvid, EINVAL);
        }
    }
}
