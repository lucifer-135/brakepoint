/* train_sim: the simulated train and its sensors. Every 10 ms it reads the
 * brake actually applied by /dev/brake, advances the train model, and
 * sends one sensor sample to atp. The supervisor never sees the true
 * state; that goes to /atp_sim for the dashboard and the tests. */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include "atp_msg.h"
#include "rt.h"
#include "sensor.h"
#include "status_shm.h"
#include "train_model.h"

#define SIM_PRIO 45
#define SIM_PERIOD_NS (10ull * 1000000ull)
#define SIM_DT_S 0.01
/* Never wait for atp longer than this: if the supervisor is stopped, the
 * train must keep moving so the brake dead-man is what stops it. */
#define SEND_TIMEOUT_NS (5ull * 1000000ull)

typedef union {
    struct _pulse pulse;
    uint16_t type;
    sim_fault_msg_t fault;
    sim_restart_msg_t restart;
} sim_rx_t;

static track_t track;
static train_t train;
static sensor_state_t sensors;
static sensor_fault_t fault = SF_NONE;
static uint32_t seed = 42u;
static sim_status_t *shm;
static sim_status_t st;
static int brake_fd = -1;
static int atp_coid = -1;
static int reported_stop;
static int reported_derail;

static void restart_run(void)
{
    train_init(&train, &track);
    sensor_init(&sensors, seed);
    fault = SF_NONE;
    reported_stop = 0;
    reported_derail = 0;
}

static brake_level_t read_brake(void)
{
    if (brake_fd < 0) {
        brake_fd = open(BRAKE_PATH, O_RDONLY);
        if (brake_fd < 0) {
            return BRAKE_EMERGENCY; /* no brake controller: brakes fail applied */
        }
    }
    brake_state_t s;
    if (devctl(brake_fd, DCMD_BRAKE_GET, &s, sizeof(s), NULL) != EOK) {
        close(brake_fd);
        brake_fd = -1;
        return BRAKE_EMERGENCY;
    }
    return (brake_level_t)s.applied;
}

static void send_sample(const sensor_reading_t *r)
{
    if (atp_coid < 0) {
        atp_coid = name_open(ATP_NAME, 0);
        if (atp_coid < 0) {
            return;
        }
    }
    sensor_msg_t m;
    memset(&m, 0, sizeof(m));
    m.type = ATP_MSG_SENSOR;
    m.r = *r;
    uint64_t timeout = SEND_TIMEOUT_NS;
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &timeout, NULL);
    if (MsgSend(atp_coid, &m, sizeof(m), NULL, 0) == -1 && errno != ETIMEDOUT) {
        name_close(atp_coid); /* atp gone or restarted: reconnect next cycle */
        atp_coid = -1;
    }
}

static void tick(void)
{
    brake_level_t applied = read_brake();
    train_step(&train, &track, SIM_DT_S, applied, driver_wants_brake(&track, &train));

    sensor_reading_t r;
    if (sensor_sample(&sensors, train.v_mps, train.a_mps2, SIM_DT_S, fault, &r)) {
        r.t_ns = rt_now_ns();
        send_sample(&r);
    }

    if (train.derailed && !reported_derail) {
        printf("train_sim: DERAILED at %.0f m, %.0f km/h\n", train.pos_m,
               train.derail_speed_mps * 3.6);
        reported_derail = 1;
    } else if (!train.derailed && train.v_mps == 0.0 && train.pos_m > 100.0 && !reported_stop) {
        printf("train_sim: train stopped at %.0f m\n", train.pos_m);
        reported_stop = 1;
    }

    st.t_ns = rt_now_ns();
    st.fault = fault;
    st.pos_m = train.pos_m;
    st.v_mps = train.v_mps;
    st.a_mps2 = train.a_mps2;
    st.derailed = (uint32_t)train.derailed;
    st.derail_kmh = train.derail_speed_mps * 3.6;
    st.brake_applied = applied;
    sim_publish(shm, &st);
}

int main(int argc, char **argv)
{
    const char *track_path = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "t:s:")) != -1) {
        if (opt == 't') {
            track_path = optarg;
        } else if (opt == 's') {
            seed = (uint32_t)strtoul(optarg, NULL, 10);
        } else {
            track_path = NULL;
            break;
        }
    }
    if (track_path == NULL) {
        fprintf(stderr, "usage: train_sim -t track_file [-s seed]\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (track_load(track_path, &track) != 0) {
        fprintf(stderr, "train_sim: cannot load track file %s\n", track_path);
        return 1;
    }
    if (sim_shm_create(&shm) != 0) {
        perror("train_sim: shm " SIM_SHM_NAME);
        return 1;
    }
    name_attach_t *att = name_attach(NULL, SIM_NAME, 0);
    if (att == NULL) {
        perror("train_sim: name_attach");
        return 1;
    }
    rt_set_priority(SIM_PRIO);
    memset(&st, 0, sizeof(st));
    restart_run();
    if (rt_periodic_pulse(att->chid, RT_PULSE_TICK, SIM_PERIOD_NS, SIM_PRIO) != 0) {
        perror("train_sim: timer");
        return 1;
    }
    printf("train_sim: started on %s, seed %u, %.0f km/h at %.0f m\n", track_path, seed,
           train.v_mps * 3.6, train.pos_m);

    for (;;) {
        sim_rx_t rx;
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
        if (rx.type == SIM_MSG_FAULT && rx.fault.fault >= 0 && rx.fault.fault < SF_COUNT) {
            fault = (sensor_fault_t)rx.fault.fault;
            printf("train_sim: sensor fault %s at %.0f m\n", sensor_fault_name(fault), train.pos_m);
            MsgReply(rcvid, EOK, NULL, 0);
        } else if (rx.type == SIM_MSG_RESTART) {
            restart_run();
            st.restarts++;
            printf("train_sim: run restarted\n");
            MsgReply(rcvid, EOK, NULL, 0);
        } else {
            MsgError(rcvid, EINVAL);
        }
    }
}
