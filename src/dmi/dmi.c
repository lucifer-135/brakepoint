/* dmi: driver-machine interface server. Serves one TCP client at a time
 * with JSON lines: the track profile on connect, then a status line every
 * 50 ms built from the shared-memory segments. It accepts a few driver and
 * operator commands as JSON lines.
 *
 * The launcher starts it as an unprivileged user, so brake_rm refuses to
 * let it open /dev/brake for writing: a fault in this network-facing
 * process cannot release the brake. */
#include <arpa/inet.h>
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "atp_msg.h"
#include "ctl.h"
#include "rt.h"
#include "status_shm.h"
#include "track.h"

#define SEND_PERIOD_NS (50ull * 1000000ull)
#define LINE_MAX_LEN 256
#define NEXT_TARGET_HORIZON_M 8000.0

static track_t track;
static const atp_status_t *atp_shm;
static const sim_status_t *sim_shm;
static const launcher_status_t *launcher_shm;
static int brake_fd = -1;

typedef struct {
    char buf[4096];
    size_t len;
} out_t;

static void put(out_t *o, const char *fmt, ...)
{
    if (o->len >= sizeof(o->buf)) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(o->buf + o->len, sizeof(o->buf) - o->len, fmt, ap);
    va_end(ap);
    if (n > 0) {
        o->len += (size_t)n;
    }
}

/* JSON has no NaN or infinity: send null instead. */
static void put_num(out_t *o, const char *key, double v)
{
    if (isfinite(v)) {
        put(o, "\"%s\":%.3f,", key, v);
    } else {
        put(o, "\"%s\":null,", key);
    }
}

static int send_all(int fd, const char *p, size_t len)
{
    while (len > 0) {
        ssize_t n = send(fd, p, len, 0);
        if (n <= 0) {
            return -1;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int send_track(int fd)
{
    out_t o = {.len = 0};
    put(&o, "{\"type\":\"track\",\"end\":%.1f,\"seg\":[", track.end_m);
    for (int i = 0; i < track.nseg; i++) {
        const segment_t *s = &track.seg[i];
        put(&o, "%s[%.1f,%.1f,%.1f,%d]", i ? "," : "", s->start_m, s->end_m, s->limit_mps * 3.6,
            s->is_curve);
    }
    put(&o, "],\"bal\":[");
    for (int i = 0; i < track.nbal; i++) {
        put(&o, "%s[%.1f,%.1f]", i ? "," : "", track.bal[i].pos_m, track.bal[i].check_limit_mps * 3.6);
    }
    put(&o, "]}\n");
    return send_all(fd, o.buf, o.len);
}

static void open_sources(void)
{
    if (atp_shm == NULL) {
        (void)status_shm_open_ro(&atp_shm);
    }
    if (sim_shm == NULL) {
        (void)sim_shm_open_ro(&sim_shm);
    }
    if (launcher_shm == NULL) {
        (void)launcher_shm_open_ro(&launcher_shm);
    }
    if (brake_fd < 0) {
        brake_fd = open(BRAKE_PATH, O_RDONLY);
    }
}

static int send_status(int fd)
{
    atp_status_t a;
    sim_status_t s;
    launcher_status_t l;
    brake_state_t b;
    open_sources();
    memset(&a, 0, sizeof(a));
    memset(&s, 0, sizeof(s));
    memset(&l, 0, sizeof(l));
    memset(&b, 0, sizeof(b));
    int have_atp = atp_shm != NULL && status_snapshot(atp_shm, &a) == 0;
    if (sim_shm != NULL) {
        (void)sim_snapshot(sim_shm, &s);
    }
    if (launcher_shm != NULL) {
        (void)launcher_snapshot(launcher_shm, &l);
    }
    if (brake_fd >= 0 && devctl(brake_fd, DCMD_BRAKE_GET, &b, sizeof(b), NULL) != EOK) {
        close(brake_fd);
        brake_fd = -1;
    }

    out_t o = {.len = 0};
    put(&o, "{\"type\":\"status\",\"atp\":%d,\"mode\":\"%s\",", have_atp,
        a.mode == MODE_LEGACY ? "legacy" : "supervised");
    put_num(&o, "pos", a.pos_m);
    put_num(&o, "v", a.v_used * 3.6);
    put_num(&o, "vp", a.v_permitted * 3.6);
    put_num(&o, "vt", a.v_target * 3.6);
    put_num(&o, "dt", a.dist_to_target);
    put_num(&o, "debi", a.d_ebi);
    put_num(&o, "k", a.ai_k);
    put_num(&o, "e", a.e_final);
    put_num(&o, "first_brake", a.first_brake_m);
    put(&o, "\"level\":%u,\"brake\":%u,\"latched\":%u,\"faults\":%u,\"ai\":%u,", a.level, a.brake,
        a.latched, a.latched_faults, a.ai_enabled);
    put(&o, "\"g_applied\":%u,\"g_relax\":%u,\"g_invalid\":%u,\"g_stale\":%u,", a.guard.applied,
        a.guard.relax_blocked, a.guard.invalid_ignored, a.guard.stale_ignored);
    put(&o, "\"cycles\":%llu,\"missed\":%u,\"cmax_us\":%u,\"model\":\"%.11s\",",
        (unsigned long long)a.cycles, a.missed_cycles, a.max_compute_us, a.weights_hash);
    put_num(&o, "sim_pos", s.pos_m);
    put_num(&o, "sim_v", s.v_mps * 3.6);
    put_num(&o, "derail_v", s.derail_kmh);
    put(&o, "\"derailed\":%u,\"fault\":\"%s\",", s.derailed, sensor_fault_name((sensor_fault_t)s.fault));
    put(&o, "\"dm_trips\":%u,\"brake_applied\":%u,\"brake_latched\":%u,", b.deadman_trips,
        b.applied, b.latched);
    /* The next lower speed limit ahead, for the driver display. atp reports
     * a target only once it constrains the permitted speed. */
    target_t tg[TRACK_MAX_SEG + 1];
    int nt = track_targets(&track, a.pos_m, NEXT_TARGET_HORIZON_M, tg, TRACK_MAX_SEG + 1);
    if (nt > 0) {
        put_num(&o, "nt_v", tg[0].v_mps * 3.6);
        put_num(&o, "nt_d", tg[0].pos_m - a.pos_m);
    }
    put(&o, "\"r_adv\":%u,\"r_dmi\":%u}\n", l.restarts_advisor, l.restarts_dmi);
    return send_all(fd, o.buf, o.len);
}

/* Commands from the dashboard, one JSON object per line. The parsing is
 * deliberately literal: anything not recognised is ignored. */
static void handle_line(const char *line)
{
    int err = 0;
    if (strstr(line, "\"cmd\":\"reset\"") != NULL) {
        err = ctl_reset();
    } else if (strstr(line, "\"cmd\":\"restart\"") != NULL) {
        err = ctl_restart(strstr(line, "\"legacy\"") != NULL ? MODE_LEGACY : MODE_SUPERVISED);
    } else if (strstr(line, "\"cmd\":\"fault\"") != NULL) {
        const char *p = strstr(line, "\"name\":\"");
        char name[32] = "";
        if (p != NULL && sscanf(p + 8, "%31[a-z_]", name) == 1) {
            err = ctl_fault(name);
        }
    } else if (strstr(line, "\"cmd\":\"ai\"") != NULL) {
        const char *p = strstr(line, "\"value\":\"");
        char value[16] = "";
        if (p != NULL && sscanf(p + 9, "%15[a-z]", value) == 1) {
            err = ctl_ai(value);
        }
    } else {
        return;
    }
    printf("dmi: command %s -> %s\n", line, err == 0 ? "ok" : strerror(err));
}

static void serve(int fd)
{
    char line[LINE_MAX_LEN];
    size_t line_len = 0;
    uint64_t next = rt_now_ns();
    if (send_track(fd) != 0) {
        return;
    }
    for (;;) {
        uint64_t now = rt_now_ns();
        if (now >= next) {
            if (send_status(fd) != 0) {
                return;
            }
            next += SEND_PERIOD_NS;
            if (next < now) {
                next = now + SEND_PERIOD_NS;
            }
            continue;
        }
        struct pollfd pfd = {.fd = fd, .events = POLLIN};
        int wait_ms = (int)((next - now) / 1000000ull) + 1;
        if (poll(&pfd, 1, wait_ms) <= 0) {
            continue;
        }
        char buf[256];
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) {
            return;
        }
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                line[line_len] = '\0';
                handle_line(line);
                line_len = 0;
            } else if (line_len + 1 < sizeof(line)) {
                line[line_len++] = buf[i];
            }
        }
    }
}

int main(int argc, char **argv)
{
    int port = 7070;
    const char *track_path = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "p:t:")) != -1) {
        if (opt == 'p') {
            port = atoi(optarg);
        } else if (opt == 't') {
            track_path = optarg;
        } else {
            track_path = NULL;
            break;
        }
    }
    if (track_path == NULL) {
        fprintf(stderr, "usage: dmi -t track_file [-p port]\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    if (track_load(track_path, &track) != 0) {
        fprintf(stderr, "dmi: cannot load track file %s\n", track_path);
        return 1;
    }

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (lfd < 0 || bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(lfd, 1) != 0) {
        perror("dmi: listen");
        return 1;
    }
    int wfd = open(BRAKE_PATH, O_WRONLY);
    printf("dmi: listening on port %d, uid %d, write access to %s: %s\n", port, (int)getuid(),
           BRAKE_PATH, wfd >= 0 ? "GRANTED" : strerror(errno));
    if (wfd >= 0) {
        close(wfd);
    }

    for (;;) {
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0) {
            continue;
        }
        printf("dmi: client connected\n");
        serve(fd);
        close(fd);
        printf("dmi: client disconnected\n");
    }
}
