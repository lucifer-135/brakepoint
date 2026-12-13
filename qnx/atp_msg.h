/* Messages between the QNX processes. Servers register their names with
 * name_attach(); clients connect with name_open(). Message types start
 * above _IO_MAX so they never clash with resource-manager I/O messages. */
#ifndef ATP_MSG_H
#define ATP_MSG_H

#include <devctl.h>
#include <stdint.h>
#include <sys/iomsg.h>

#include "brake_logic.h"
#include "odo_features.h"
#include "sensor.h"

#define ATP_NAME "atp"
#define SIM_NAME "train_sim"
#define ADVISOR_NAME "advisor"
#define BRAKE_PATH "/dev/brake"

enum {
    ATP_MSG_SENSOR = _IO_MAX + 1, /* train_sim -> atp, every 10 ms */
    ATP_MSG_GET_WINDOW,           /* advisor -> atp, last FEAT_WINDOW samples */
    ATP_MSG_ADVICE,               /* advisor -> atp */
    ATP_MSG_DRIVER,               /* driver controls -> atp */
    ATP_MSG_CTRL,                 /* operator settings -> atp */
    SIM_MSG_FAULT,                /* fault injection -> train_sim */
    SIM_MSG_RESTART,              /* new run -> train_sim */
    ADV_MSG_INJECT                /* test injection -> advisor */
};

typedef struct {
    uint16_t type;
    uint16_t pad[3];
    sensor_reading_t r;
} sensor_msg_t;

typedef struct {
    uint16_t type;
} get_window_msg_t;

typedef struct {
    int32_t n; /* samples present, oldest first */
    int32_t pad;
    sensor_reading_t r[FEAT_WINDOW];
} window_reply_t;

typedef struct {
    uint16_t type;
    uint16_t pad[3];
    double k;      /* multiplier on the speed-error fraction */
    uint64_t t_ns; /* when the advice was computed */
} advice_msg_t;

enum { DRV_RESET = 1 };

typedef struct {
    uint16_t type;
    uint16_t cmd;
} driver_msg_t;

/* CTRL_RESTART starts a new run in the mode given as value: the supervisor
 * state is cleared, and the operator restarts the simulator with it. */
enum { CTRL_AI_ENABLE = 1, CTRL_MODE = 2, CTRL_RESTART = 3 };

typedef struct {
    uint16_t type;
    uint16_t what;
    int32_t value;
} ctrl_msg_t;

typedef struct {
    uint16_t type;
    uint16_t pad;
    int32_t fault; /* sensor_fault_t */
} sim_fault_msg_t;

typedef struct {
    uint16_t type;
} sim_restart_msg_t;

/* What the advisor sends instead of its real output, to show that the
 * guard in atp rejects it: a request to narrow the margin, or garbage. */
enum { INJ_NONE = 0, INJ_RELAX = 1, INJ_NAN = 2 };

typedef struct {
    uint16_t type;
    uint16_t pad;
    int32_t mode; /* INJ_* */
} adv_inject_msg_t;

#define ADV_RELAX_K 0.2

#define DCMD_BRAKE_SET __DIOT(_DCMD_MISC, 0x41, brake_cmd_t)
#define DCMD_BRAKE_GET __DIOF(_DCMD_MISC, 0x42, brake_state_t)
#define DCMD_BRAKE_RESET __DION(_DCMD_MISC, 0x43)

#endif
