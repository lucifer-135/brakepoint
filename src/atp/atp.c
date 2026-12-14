/* atp: the onboard supervisor process. Every 10 ms (timer pulse) it runs
 * atp_core_step() on the newest sensor sample, commands /dev/brake and
 * publishes its state to /atp_status. Messages from the simulator, the
 * AI advisor and the driver arrive on the same channel, so one thread
 * owns all state and nothing needs a lock. */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/trace.h>
#include <unistd.h>

#include "atp_core.h"
#include "atp_msg.h"
#include "mlp.h"
#include "rt.h"
#include "status_shm.h"

#define ATP_PRIO 50
#define LATE_NS (ATP_PERIOD_NS + ATP_PERIOD_NS / 2)
/* User trace events, visible in a kernel trace (tools/trace.sh):
 * 100 = cycle start (cycle number), 101 = cycle end (compute time in us). */
#define TRACE_CYCLE_START 100
#define TRACE_CYCLE_END 101

typedef union {
    struct _pulse pulse;
    uint16_t type;
    sensor_msg_t sensor;
    advice_msg_t advice;
    driver_msg_t driver;
    ctrl_msg_t ctrl;
} atp_rx_t;

static atp_core_t core;
static track_t track;
static atp_status_t *shm;
static atp_status_t st;
static atp_output_t last_out;
static int brake_fd = -1;
static sensor_reading_t latest;
static sensor_reading_t window[FEAT_WINDOW];
static int window_n;
static int window_head;
static int have_new;
static ai_advice_t advice;
static int ai_enabled = 1;
static uint32_t brake_seq;
static uint64_t last_cycle_ns;

static const char *level_name(sup_level_t l)
{
    static const char *const names[] = {"NORMAL", "INDICATION", "OVERSPEED", "WARNING", "SBI", "EBI"};
    return (unsigned)l < sizeof(names) / sizeof(names[0]) ? names[l] : "?";
}

static void on_sensor(const sensor_reading_t *r)
{
    latest = *r;
    have_new = 1;
    window[window_head] = *r;
    window_head = (window_head + 1) % FEAT_WINDOW;
    if (window_n < FEAT_WINDOW) {
        window_n++;
    }
}

static void reply_window(int rcvid)
{
    window_reply_t w;
    memset(&w, 0, sizeof(w));
    w.n = window_n;
    int start = (window_head - window_n + FEAT_WINDOW) % FEAT_WINDOW;
    for (int i = 0; i < window_n; i++) {
        w.r[i] = window[(start + i) % FEAT_WINDOW];
    }
    MsgReply(rcvid, EOK, &w, sizeof(w));
}

static void report_changes(const atp_output_t *out)
{
    if (out->level != last_out.level) {
        printf("atp: %s at %.0f m, %.1f km/h (permitted %.1f km/h)\n", level_name(out->level),
               out->pos_m, out->v_used * 3.6, out->v_permitted * 3.6);
    }
    uint32_t new_faults = out->latched_faults & ~last_out.latched_faults;
    if (new_faults != 0) {
        printf("atp: fault 0x%02x latched (stale=1 disagree=2 deadline=4 seq=8 track_end=16); "
               "emergency brake\n",
               new_faults);
    }
}

static void run_cycle(void)
{
    uint64_t t0 = rt_now_ns();
    TraceEvent(_NTO_TRACE_INSERTSUSEREVENT, TRACE_CYCLE_START, (int)(st.cycles + 1), 0);
    if (last_cycle_ns != 0 && t0 - last_cycle_ns > LATE_NS) {
        atp_core_note_missed_cycle(&core);
        st.missed_cycles++;
    } else {
        atp_core_note_cycle_ok(&core);
    }
    last_cycle_ns = t0;

    atp_output_t out;
    atp_core_step(&core, &latest, have_new, t0, &advice, ai_enabled, &out);
    have_new = 0;

    brake_cmd_t cmd = {.seq = ++brake_seq, .level = out.brake};
    if (devctl(brake_fd, DCMD_BRAKE_SET, &cmd, sizeof(cmd), NULL) != EOK) {
        st.brake_errors++;
    }
    if (out.brake != BRAKE_NONE && core.have_reading && st.first_brake_m < 0.0) {
        st.first_brake_m = out.pos_m;
    }
    report_changes(&out);
    last_out = out;

    st.t_ns = t0;
    st.cycles++;
    st.mode = core.mode;
    st.level = out.level;
    st.brake = out.brake;
    st.fault_flags = out.fault_flags;
    st.latched_faults = out.latched_faults;
    st.latched = (uint32_t)out.latched;
    st.ai_enabled = (uint32_t)ai_enabled;
    st.pos_m = out.pos_m;
    st.v_used = out.v_used;
    st.v_true = out.v_true;
    st.v_permitted = out.v_permitted;
    st.dist_to_target = out.dist_to_target;
    st.v_target = out.v_target;
    st.d_ebi = out.d_ebi;
    st.e_final = out.e_final;
    st.ai_k = advice.valid ? advice.k : 1.0;
    st.guard = core.gs;
    uint64_t compute_us = (rt_now_ns() - t0) / 1000ull;
    st.last_compute_us = (uint32_t)compute_us;
    if (st.last_compute_us > st.max_compute_us) {
        st.max_compute_us = st.last_compute_us;
    }
    status_publish(shm, &st);
    TraceEvent(_NTO_TRACE_INSERTSUSEREVENT, TRACE_CYCLE_END, (int)st.last_compute_us, 0);
}

/* The full size of each message type atp accepts. */
static size_t msg_size(uint16_t type)
{
    switch (type) {
    case ATP_MSG_SENSOR:
        return sizeof(sensor_msg_t);
    case ATP_MSG_GET_WINDOW:
        return sizeof(get_window_msg_t);
    case ATP_MSG_ADVICE:
        return sizeof(advice_msg_t);
    case ATP_MSG_DRIVER:
        return sizeof(driver_msg_t);
    case ATP_MSG_CTRL:
        return sizeof(ctrl_msg_t);
    default:
        return sizeof(uint16_t);
    }
}

static void on_driver(int rcvid, const driver_msg_t *m)
{
    if (m->cmd != DRV_RESET) {
        MsgError(rcvid, EINVAL);
        return;
    }
    if (atp_core_request_reset(&core, last_out.v_used) != 0) {
        printf("atp: driver reset refused (latched=%d, %.1f km/h)\n", core.latched,
               last_out.v_used * 3.6);
        MsgError(rcvid, EBUSY);
        return;
    }
    /* Also clear a dead-man latch in the brake stage, if there is one. */
    (void)devctl(brake_fd, DCMD_BRAKE_RESET, NULL, 0, NULL);
    printf("atp: driver reset accepted at standstill\n");
    MsgReply(rcvid, EOK, NULL, 0);
}

static void on_ctrl(int rcvid, const ctrl_msg_t *m)
{
    if (m->what == CTRL_AI_ENABLE) {
        ai_enabled = m->value != 0;
        printf("atp: AI advisor %s\n", ai_enabled ? "enabled" : "disabled");
        MsgReply(rcvid, EOK, NULL, 0);
    } else if (m->what == CTRL_MODE && (m->value == MODE_SUPERVISED || m->value == MODE_LEGACY)) {
        /* Switching to the weaker legacy mode while moving would drop
         * protection mid-run, so mode changes need standstill. */
        if (last_out.v_used >= 0.1) {
            MsgError(rcvid, EBUSY);
            return;
        }
        core.mode = (atp_mode_t)m->value;
        printf("atp: mode %s\n", core.mode == MODE_LEGACY ? "legacy" : "supervised");
        MsgReply(rcvid, EOK, NULL, 0);
    } else if (m->what == CTRL_RESTART && (m->value == MODE_SUPERVISED || m->value == MODE_LEGACY)) {
        /* A new simulated run: forget the previous run's samples and faults
         * (its sequence numbers would otherwise read as going backwards).
         * The core accepts it only when the newest sample shows standstill
         * or the simulator's own new run, so whichever process sends this
         * cannot release the brake of a moving train. */
        if (atp_core_request_restart(&core, (atp_mode_t)m->value) != 0) {
            MsgError(rcvid, EBUSY);
            return;
        }
        window_n = 0;
        window_head = 0;
        have_new = 0;
        advice.valid = 0;
        last_cycle_ns = 0;
        memset(&last_out, 0, sizeof(last_out));
        st.cycles = 0;
        st.missed_cycles = 0;
        st.max_compute_us = 0;
        st.brake_errors = 0;
        st.first_brake_m = -1.0;
        (void)devctl(brake_fd, DCMD_BRAKE_RESET, NULL, 0, NULL);
        printf("atp: new run, mode %s\n", core.mode == MODE_LEGACY ? "legacy" : "supervised");
        MsgReply(rcvid, EOK, NULL, 0);
    } else {
        MsgError(rcvid, EINVAL);
    }
}

int main(int argc, char **argv)
{
    const char *track_path = NULL;
    atp_mode_t mode = MODE_SUPERVISED;
    int opt;
    while ((opt = getopt(argc, argv, "t:m:n")) != -1) {
        if (opt == 't') {
            track_path = optarg;
        } else if (opt == 'm' && strcmp(optarg, "legacy") == 0) {
            mode = MODE_LEGACY;
        } else if (opt == 'm' && strcmp(optarg, "supervised") == 0) {
            mode = MODE_SUPERVISED;
        } else if (opt == 'n') {
            ai_enabled = 0;
        } else {
            track_path = NULL;
            break;
        }
    }
    if (track_path == NULL) {
        fprintf(stderr, "usage: atp -t track_file [-m supervised|legacy] [-n (AI off)]\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (track_load(track_path, &track) != 0) {
        fprintf(stderr, "atp: cannot load track file %s; refusing to start\n", track_path);
        return 1;
    }
    brake_fd = open(BRAKE_PATH, O_WRONLY);
    if (brake_fd < 0) {
        perror("atp: open " BRAKE_PATH);
        return 1;
    }
    if (status_shm_create(&shm) != 0) {
        perror("atp: shm " STATUS_SHM_NAME);
        return 1;
    }
    name_attach_t *att = name_attach(NULL, ATP_NAME, 0);
    if (att == NULL) {
        perror("atp: name_attach");
        return 1;
    }
    rt_set_priority(ATP_PRIO);
    atp_core_init(&core, &track, mode, atp_params_default());

    memset(&st, 0, sizeof(st));
    st.first_brake_m = -1.0;
    snprintf(st.weights_hash, sizeof(st.weights_hash), "%s", mlp_weights_hash());
    last_out.level = LVL_NORMAL;

    if (rt_periodic_pulse(att->chid, RT_PULSE_TICK, ATP_PERIOD_NS, ATP_PRIO) != 0) {
        perror("atp: timer");
        return 1;
    }
    printf("atp: started, mode %s, track %s, AI %s, model %s\n",
           mode == MODE_LEGACY ? "legacy" : "supervised", track_path, ai_enabled ? "on" : "off",
           st.weights_hash);

    for (;;) {
        atp_rx_t rx;
        struct _msg_info info;
        int rcvid = MsgReceive(att->chid, &rx, sizeof(rx), &info);
        if (rcvid == -1) {
            continue;
        }
        if (rcvid == 0) {
            if (rx.pulse.code == RT_PULSE_TICK) {
                run_cycle();
            } else if (rx.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(rx.pulse.scoid);
            }
            continue;
        }
        /* A short message would leave the rest of rx as stale stack bytes. */
        if (info.msglen < (ssize_t)sizeof(rx.type)) {
            MsgError(rcvid, EBADMSG);
            continue;
        }
        if (rt_answer_io(rcvid, rx.type)) {
            continue;
        }
        if (info.msglen < (ssize_t)msg_size(rx.type)) {
            MsgError(rcvid, EBADMSG);
            continue;
        }
        switch (rx.type) {
        case ATP_MSG_SENSOR:
            on_sensor(&rx.sensor.r);
            MsgReply(rcvid, EOK, NULL, 0);
            break;
        case ATP_MSG_GET_WINDOW:
            reply_window(rcvid);
            break;
        case ATP_MSG_ADVICE:
            advice.k = rx.advice.k;
            advice.t_ns = rx.advice.t_ns;
            advice.valid = 1;
            MsgReply(rcvid, EOK, NULL, 0);
            break;
        case ATP_MSG_DRIVER:
            on_driver(rcvid, &rx.driver);
            break;
        case ATP_MSG_CTRL:
            on_ctrl(rcvid, &rx.ctrl);
            break;
        default:
            MsgError(rcvid, ENOSYS);
            break;
        }
    }
}
