/* launcher: starts the non-safety processes with their priorities and
 * credentials, and restarts the advisor and the display server when they
 * die. It learns about deaths from the process manager
 * (PROCMGR_EVENT_PROCESS_DEATH) instead of polling.
 *
 * It does not restart train_sim or atp: if the simulator dies, atp sees
 * stale samples and brakes; if atp dies, the brake dead-man latches.
 * Restarting the supervisor automatically would hide that failure. */
#include <errno.h>
#include <sched.h>
#include <secpol/secpol.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <sys/sysmgr.h>
#include <sys/wait.h>
#include <unistd.h>

#include "atp_msg.h"
#include "rt.h"
#include "status_shm.h"

#define LAUNCHER_PRIO 20
#define PULSE_DEATH (_PULSE_CODE_MINAVAIL + 2)
#define MAX_RESTARTS 50
#define MAX_ARGS 10

typedef struct {
    const char *label;
    const char *name; /* name_attach name, or NULL */
    char *argv[MAX_ARGS];
    int prio;
    int restart;
    uid_t uid; /* 0: inherit */
    const char *type; /* security policy type; ignored when no policy is in use */
    pid_t pid;
    uint32_t restarts;
} child_t;

extern char **environ;

static launcher_status_t *shm;
static launcher_status_t st;

static pid_t spawn_child(child_t *c)
{
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = c->prio;
    posix_spawnattr_setschedpolicy(&attr, SCHED_FIFO);
    posix_spawnattr_setschedparam(&attr, &sp);
    uint32_t flags = POSIX_SPAWN_SETSCHEDULER | POSIX_SPAWN_SETSCHEDPARAM;
    if (c->uid != 0) {
        posix_spawnattr_setcred(&attr, c->uid, (gid_t)c->uid);
        flags |= POSIX_SPAWN_SETCRED;
    }
    posix_spawnattr_setxflags(&attr, flags);
    /* Called after setxflags, which would clear the POSIX_SPAWN_SETTYPEID
     * flag this sets. Without a security policy it does nothing. */
    if (secpol_posix_spawnattr_settypeid(NULL, &attr, c->type, SECPOL_TYPE_NAME) != 0) {
        printf("launcher: cannot set type %s for %s\n", c->type, c->label);
        posix_spawnattr_destroy(&attr);
        return -1;
    }

    pid_t pid = -1;
    int err = posix_spawn(&pid, c->argv[0], NULL, &attr, c->argv, environ);
    posix_spawnattr_destroy(&attr);
    if (err != 0) {
        printf("launcher: cannot start %s: %s\n", c->argv[0], strerror(err));
        return -1;
    }
    printf("launcher: started %s pid %d prio %d%s\n", c->label, (int)pid, c->prio,
           c->uid != 0 ? " as unprivileged user" : "");
    return pid;
}

static int name_present(const char *name)
{
    int coid = name_open(name, 0);
    if (coid == -1) {
        return 0;
    }
    name_close(coid);
    return 1;
}

static void publish(child_t *kids, int n)
{
    for (int i = 0; i < n; i++) {
        if (strcmp(kids[i].label, "advisor") == 0) {
            st.restarts_advisor = kids[i].restarts;
        } else if (strcmp(kids[i].label, "dmi") == 0) {
            st.restarts_dmi = kids[i].restarts;
        }
    }
    launcher_publish(shm, &st);
}

static void on_death(child_t *kids, int n)
{
    for (int i = 0; i < n; i++) {
        child_t *c = &kids[i];
        int status;
        if (c->pid <= 0 || waitpid(c->pid, &status, WNOHANG) != c->pid) {
            continue;
        }
        printf("launcher: %s pid %d exited (status 0x%x)\n", c->label, (int)c->pid, status);
        c->pid = -1;
        if (!c->restart) {
            if (strcmp(c->label, "train_sim") == 0) {
                st.train_sim_exits++;
            }
            continue;
        }
        if (c->restarts >= MAX_RESTARTS) {
            printf("launcher: %s restarted %u times, giving up\n", c->label, c->restarts);
            continue;
        }
        c->restarts++;
        printf("launcher: restart %s %u\n", c->label, c->restarts);
        c->pid = spawn_child(c);
    }
    publish(kids, n);
}

int main(int argc, char **argv)
{
    char *dir = ".";
    char *track = NULL;
    char *seed = "42";
    char *port = "7070";
    uid_t dmi_uid = 1000;
    int opt;
    while ((opt = getopt(argc, argv, "d:t:s:p:u:")) != -1) {
        switch (opt) {
        case 'd': dir = optarg; break;
        case 't': track = optarg; break;
        case 's': seed = optarg; break;
        case 'p': port = optarg; break;
        case 'u': dmi_uid = (uid_t)atoi(optarg); break;
        default: track = NULL; break;
        }
    }
    if (track == NULL) {
        fprintf(stderr, "usage: launcher -t track_file [-d bin_dir] [-s seed] [-p dmi_port] "
                        "[-u dmi_uid]\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    static char sim_path[256], adv_path[256], dmi_path[256];
    snprintf(sim_path, sizeof(sim_path), "%s/train_sim", dir);
    snprintf(adv_path, sizeof(adv_path), "%s/advisor", dir);
    snprintf(dmi_path, sizeof(dmi_path), "%s/dmi", dir);
    child_t kids[] = {
        {"train_sim", SIM_NAME, {sim_path, "-t", track, "-s", seed, NULL}, 45, 0, 0, "sim_t", -1, 0},
        {"advisor", ADVISOR_NAME, {adv_path, NULL}, 12, 1, 0, "advisor_t", -1, 0},
        {"dmi", NULL, {dmi_path, "-p", port, "-t", track, NULL}, 10, 1, dmi_uid, "dmi_t", -1, 0},
    };
    int n = (int)(sizeof(kids) / sizeof(kids[0]));

    if (launcher_shm_create(&shm) != 0) {
        perror("launcher: shm " LAUNCHER_SHM_NAME);
        return 1;
    }
    memset(&st, 0, sizeof(st));
    rt_set_priority(LAUNCHER_PRIO);

    int chid = ChannelCreate(0);
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (chid == -1 || coid == -1) {
        perror("launcher: channel");
        return 1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, LAUNCHER_PRIO, PULSE_DEATH, 0);
    if (MsgRegisterEvent(&ev, SYSMGR_COID) == -1) {
        perror("launcher: MsgRegisterEvent");
        return 1;
    }
    if (procmgr_event_notify_add(PROCMGR_EVENT_PROCESS_DEATH, &ev) == -1) {
        perror("launcher: procmgr_event_notify_add");
        return 1;
    }

    for (int i = 0; i < n; i++) {
        if (kids[i].name != NULL && name_present(kids[i].name)) {
            printf("launcher: %s already running, not started\n", kids[i].label);
            continue;
        }
        kids[i].pid = spawn_child(&kids[i]);
    }
    publish(kids, n);

    for (;;) {
        struct _pulse pulse;
        if (MsgReceivePulse(chid, &pulse, sizeof(pulse), NULL) == -1) {
            continue;
        }
        if (pulse.code == PULSE_DEATH) {
            on_death(kids, n);
        }
    }
}
