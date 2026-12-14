/* brake_rm: the brake output stage, as a QNX resource manager at /dev/brake.
 *
 * A write open needs two things: the user ID given with -u, and the
 * "write" permission of the security policy class "brake". Everyone else
 * gets EPERM, so a crashed or compromised display process cannot release
 * the brake, even when it runs as root. Without a security policy the
 * permission check falls back to "client is root" (see the QNX docs,
 * "Checking custom permissions when no policy is used"). A 10 ms timer pulse drives the
 * dead-man: once commands have started, a gap of more than 50 ms latches
 * the emergency brake until an explicit reset. */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* sys/iofunc.h must come first: it sets RESMGR_OCB_T for sys/dispatch.h. */
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <secpol/secpol.h>
#include <unistd.h>

#include "atp_msg.h"
#include "brake_logic.h"
#include "rt.h"

#define BRAKE_PRIO 60
#define TICK_NS (10ull * 1000000ull)

static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;
static iofunc_attr_t attr;
static brake_logic_t brake;
static uid_t writer_uid;
static secpol_permission_t *write_permission;
static char read_buf[160];

static int io_open(resmgr_context_t *ctp, io_open_t *msg, RESMGR_HANDLE_T *handle, void *extra)
{
    if (msg->connect.ioflag & _IO_FLAG_WR) {
        struct _client_info *info = NULL;
        if (iofunc_client_info_ext(ctp, 0, &info, 0) != EOK) {
            return EPERM;
        }
        uid_t uid = info->cred.euid;
        pid_t pid = info->pid;
        iofunc_client_info_ext_free(&info);
        if (secpol_check_permission(&ctp->info, 0, write_permission) != 0) {
            printf("brake_rm: refused write open from pid %d: no brake write permission\n", (int)pid);
            return EPERM;
        }
        if (uid != writer_uid) {
            printf("brake_rm: refused write open from uid %d (pid %d)\n", (int)uid, (int)pid);
            return EPERM;
        }
    }
    return iofunc_open_default(ctp, msg, handle, extra);
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) {
        return status;
    }
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) {
        return ENOSYS;
    }
    brake_state_t s = brake_logic_state(&brake, rt_now_ns());
    int len = snprintf(read_buf, sizeof(read_buf),
                       "applied=%u latched=%u deadman_trips=%u last_cmd_age_ms=%u\n", s.applied,
                       s.latched, s.deadman_trips, s.last_cmd_age_ms);
    off_t off = ocb->offset;
    if (off >= len) {
        _IO_SET_READ_NBYTES(ctp, 0);
        return _RESMGR_NPARTS(0);
    }
    size_t n = (size_t)(len - off);
    if (n > _IO_READ_GET_NBYTES(msg)) {
        n = _IO_READ_GET_NBYTES(msg);
    }
    ocb->offset += (off_t)n;
    _IO_SET_READ_NBYTES(ctp, n);
    return _RESMGR_PTR(ctp, read_buf + off, n);
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb)
{
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) {
        return status;
    }
    void *data = _DEVCTL_DATA(msg->i);
    uint64_t now = rt_now_ns();

    switch ((unsigned)msg->i.dcmd) {
    case DCMD_BRAKE_SET: {
        if (!(ocb->ioflag & _IO_FLAG_WR)) {
            return EBADF;
        }
        if (msg->i.nbytes < sizeof(brake_cmd_t)) {
            return EINVAL;
        }
        brake_cmd_t cmd;
        memcpy(&cmd, data, sizeof(cmd));
        brake_logic_on_cmd(&brake, cmd.level, now);
        memset(&msg->o, 0, sizeof(msg->o));
        return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o));
    }
    case DCMD_BRAKE_GET: {
        brake_state_t s = brake_logic_state(&brake, now);
        memset(&msg->o, 0, sizeof(msg->o));
        msg->o.nbytes = sizeof(s);
        memcpy(_DEVCTL_DATA(msg->o), &s, sizeof(s));
        return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + sizeof(s));
    }
    case DCMD_BRAKE_RESET:
        if (!(ocb->ioflag & _IO_FLAG_WR)) {
            return EBADF;
        }
        if (brake_logic_reset(&brake) != 0) {
            return EALREADY;
        }
        printf("brake_rm: dead-man latch reset\n");
        memset(&msg->o, 0, sizeof(msg->o));
        return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o));
    default:
        return ENOSYS;
    }
}

static int on_tick(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)ctp;
    (void)code;
    (void)flags;
    (void)handle;
    uint64_t now = rt_now_ns();
    uint32_t trips = brake.deadman_trips;
    brake_logic_on_tick(&brake, now);
    if (brake.deadman_trips != trips) {
        brake_state_t s = brake_logic_state(&brake, now);
        printf("brake_rm: dead-man trip, no command for %u ms; emergency brake latched\n",
               s.last_cmd_age_ms);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int opt;
    int have_uid = 0;
    while ((opt = getopt(argc, argv, "u:")) != -1) {
        if (opt == 'u') {
            writer_uid = (uid_t)atoi(optarg);
            have_uid = 1;
        } else {
            fprintf(stderr, "usage: brake_rm -u writer_uid\n");
            return 1;
        }
    }
    if (!have_uid) {
        fprintf(stderr, "usage: brake_rm -u writer_uid\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    write_permission = secpol_get_permission(NULL, "brake", "write", 0);
    if (write_permission == NULL) {
        perror("brake_rm: secpol_get_permission brake write");
        return 1;
    }

    dispatch_t *dpp = dispatch_create();
    if (dpp == NULL) {
        perror("brake_rm: dispatch_create");
        return 1;
    }
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    connect_funcs.open = io_open;
    io_funcs.read = io_read;
    io_funcs.devctl = io_devctl;
    iofunc_attr_init(&attr, S_IFCHR | 0666, NULL, NULL);

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048;
    if (resmgr_attach(dpp, &rattr, BRAKE_PATH, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &attr) ==
        -1) {
        perror("brake_rm: resmgr_attach " BRAKE_PATH);
        return 1;
    }

    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_tick, NULL);
    int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (code == -1 || coid == -1) {
        perror("brake_rm: pulse setup");
        return 1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, BRAKE_PRIO, code, 0);
    timer_t timer;
    struct itimerspec its = {{0, (long)TICK_NS}, {0, (long)TICK_NS}};
    if (timer_create(CLOCK_MONOTONIC, &ev, &timer) == -1 || timer_settime(timer, 0, &its, NULL) == -1) {
        perror("brake_rm: timer");
        return 1;
    }

    rt_set_priority(BRAKE_PRIO);
    brake_logic_init(&brake, rt_now_ns());
    printf("brake_rm: %s ready, writer uid %d, dead-man %llu ms\n", BRAKE_PATH, (int)writer_uid,
           BRAKE_DEADMAN_NS / 1000000ull);

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (got == NULL) {
            perror("brake_rm: dispatch_block");
            continue;
        }
        ctp = got;
        dispatch_handler(ctp);
    }
}
