/* atpctl: command-line control and status for the running system.
 *   atpctl status                         print atp, simulator and brake state
 *   atpctl reset                          driver reset (standstill only)
 *   atpctl restart [supervised|legacy]    new simulated run in that mode
 *   atpctl ai on|off|clean|relax|nan      AI advice on/off, or test injections
 *   atpctl mode supervised|legacy         change mode (standstill only)
 *   atpctl fault <name>                   inject a sensor fault in train_sim
 *   atpctl brake-write <level>            try to command /dev/brake directly
 *                                         (refused unless run as atp's user) */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "atp_msg.h"
#include "atp_types.h"
#include "ctl.h"
#include "status_shm.h"

static int report(const char *what, int err)
{
    if (err != 0) {
        fprintf(stderr, "atpctl: %s: %s\n", what, strerror(err));
        return 1;
    }
    return 0;
}

static int brake_write(const char *level)
{
    int fd = open(BRAKE_PATH, O_WRONLY);
    if (fd < 0) {
        return report("open " BRAKE_PATH " for writing", errno);
    }
    brake_cmd_t cmd = {.seq = 0, .level = (uint32_t)atoi(level)};
    int err = devctl(fd, DCMD_BRAKE_SET, &cmd, sizeof(cmd), NULL);
    close(fd);
    return report("DCMD_BRAKE_SET", err);
}

static int print_status(void)
{
    const atp_status_t *shm;
    const sim_status_t *sim;
    atp_status_t a;
    sim_status_t s;
    if (status_shm_open_ro(&shm) != 0 || status_snapshot(shm, &a) != 0) {
        fprintf(stderr, "atpctl: no atp status (is atp running?)\n");
        return 1;
    }
    printf("mode=%s cycles=%llu missed_cycles=%u max_compute_us=%u\n",
           a.mode == MODE_LEGACY ? "legacy" : "supervised", (unsigned long long)a.cycles,
           a.missed_cycles, a.max_compute_us);
    printf("pos_m=%.1f v_kmh=%.1f v_permitted_kmh=%.1f level=%u brake=%u latched=%u faults=0x%02x\n",
           a.pos_m, a.v_used * 3.6, a.v_permitted * 3.6, a.level, a.brake, a.latched,
           a.latched_faults);
    printf("target_kmh=%.1f dist_to_target_m=%.0f first_brake_m=%.0f\n", a.v_target * 3.6,
           a.dist_to_target, a.first_brake_m);
    printf("ai_enabled=%u ai_k=%.2f e_final=%.4f guard_applied=%u relax_blocked=%u invalid=%u "
           "stale=%u model=%s\n",
           a.ai_enabled, a.ai_k, a.e_final, a.guard.applied, a.guard.relax_blocked,
           a.guard.invalid_ignored, a.guard.stale_ignored, a.weights_hash);
    const launcher_status_t *ls;
    launcher_status_t l;
    if (launcher_shm_open_ro(&ls) == 0 && launcher_snapshot(ls, &l) == 0) {
        printf("restarts_advisor=%u restarts_dmi=%u\n", l.restarts_advisor, l.restarts_dmi);
    }
    if (sim_shm_open_ro(&sim) == 0 && sim_snapshot(sim, &s) == 0) {
        printf("sim_pos_m=%.1f sim_v_kmh=%.1f derailed=%u derail_kmh=%.0f sim_fault=%s\n", s.pos_m,
               s.v_mps * 3.6, s.derailed, s.derail_kmh, sensor_fault_name((sensor_fault_t)s.fault));
    }
    return 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: atpctl status | reset | restart [supervised|legacy] | "
                    "ai on|off|clean|relax|nan | mode supervised|legacy | fault <name> | "
                    "brake-write <level>\n");
    return 2;
}

static atp_mode_t parse_mode(const char *s)
{
    return strcmp(s, "legacy") == 0 ? MODE_LEGACY : MODE_SUPERVISED;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return usage();
    }
    const char *cmd = argv[1];
    const char *arg = argc >= 3 ? argv[2] : NULL;
    if (strcmp(cmd, "status") == 0) {
        return print_status();
    }
    if (strcmp(cmd, "reset") == 0) {
        return report("reset", ctl_reset());
    }
    if (strcmp(cmd, "restart") == 0) {
        return report("restart", ctl_restart(arg != NULL ? parse_mode(arg) : MODE_SUPERVISED));
    }
    if (strcmp(cmd, "ai") == 0 && arg != NULL) {
        return report("ai", ctl_ai(arg));
    }
    if (strcmp(cmd, "mode") == 0 && arg != NULL) {
        return report("mode", ctl_mode(parse_mode(arg)));
    }
    if (strcmp(cmd, "fault") == 0 && arg != NULL) {
        return report("fault", ctl_fault(arg));
    }
    if (strcmp(cmd, "brake-write") == 0 && arg != NULL) {
        return brake_write(arg);
    }
    return usage();
}
