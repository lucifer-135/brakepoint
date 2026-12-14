#include <errno.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include "atp_msg.h"
#include "ctl.h"

static int send_to(const char *name, const void *msg, size_t len)
{
    int coid = name_open(name, 0);
    if (coid == -1) {
        return ESRCH;
    }
    long r = MsgSend(coid, msg, len, NULL, 0);
    int err = r == -1 ? errno : 0;
    name_close(coid);
    return err;
}

int ctl_reset(void)
{
    driver_msg_t m = {.type = ATP_MSG_DRIVER, .cmd = DRV_RESET};
    return send_to(ATP_NAME, &m, sizeof(m));
}

int ctl_restart(atp_mode_t mode)
{
    /* Simulator first: if atp restarted first, the old run's next sample
     * would be followed by sequence 1 and latch a sequence fault. */
    sim_restart_msg_t sm = {.type = SIM_MSG_RESTART};
    int err = send_to(SIM_NAME, &sm, sizeof(sm));
    if (err != 0) {
        return err;
    }
    /* atp accepts the new run only after its next cycle has seen the
     * restarted simulator's first sample, so a refusal (EBUSY) right after
     * the simulator restart is expected: retry for up to 0.5 s. */
    ctrl_msg_t am = {.type = ATP_MSG_CTRL, .what = CTRL_RESTART, .value = mode};
    for (int attempt = 0; attempt < 50; attempt++) {
        err = send_to(ATP_NAME, &am, sizeof(am));
        if (err != EBUSY) {
            break;
        }
        usleep(10000);
    }
    return err;
}

int ctl_fault(const char *name)
{
    sensor_fault_t f = sensor_fault_from_name(name);
    if (f == SF_COUNT) {
        return EINVAL;
    }
    sim_fault_msg_t m = {.type = SIM_MSG_FAULT, .fault = f};
    return send_to(SIM_NAME, &m, sizeof(m));
}

int ctl_ai(const char *value)
{
    if (strcmp(value, "on") == 0 || strcmp(value, "off") == 0) {
        ctrl_msg_t m = {.type = ATP_MSG_CTRL, .what = CTRL_AI_ENABLE, .value = strcmp(value, "on") == 0};
        return send_to(ATP_NAME, &m, sizeof(m));
    }
    adv_inject_msg_t m = {.type = ADV_MSG_INJECT};
    if (strcmp(value, "clean") == 0) {
        m.mode = INJ_NONE;
    } else if (strcmp(value, "relax") == 0) {
        m.mode = INJ_RELAX;
    } else if (strcmp(value, "nan") == 0) {
        m.mode = INJ_NAN;
    } else {
        return EINVAL;
    }
    return send_to(ADVISOR_NAME, &m, sizeof(m));
}

int ctl_mode(atp_mode_t mode)
{
    ctrl_msg_t m = {.type = ATP_MSG_CTRL, .what = CTRL_MODE, .value = mode};
    return send_to(ATP_NAME, &m, sizeof(m));
}
