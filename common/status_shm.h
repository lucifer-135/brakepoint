/* Read-only views of the running system in POSIX shared memory, for the
 * telemetry server and atpctl. One writer per segment; readers use the
 * seqlock generation counter and never block the writer.
 *   /atp_status  written by atp
 *   /atp_sim     written by train_sim (simulator truth, not seen by atp)
 *   /atp_launcher written by launcher (restart counts) */
#ifndef STATUS_SHM_H
#define STATUS_SHM_H

#include <stdint.h>

#include "guard.h"

#define STATUS_SHM_NAME "/atp_status"
#define SIM_SHM_NAME "/atp_sim"
#define LAUNCHER_SHM_NAME "/atp_launcher"

typedef struct {
    uint32_t gen; /* odd while the writer is updating */
    uint32_t mode;
    uint64_t t_ns;
    uint64_t cycles;
    uint32_t missed_cycles;  /* total late cycles since start */
    uint32_t max_compute_us;
    uint32_t last_compute_us;
    uint32_t level;          /* sup_level_t */
    uint32_t brake;          /* brake_level_t commanded */
    uint32_t fault_flags;
    uint32_t latched_faults;
    uint32_t latched;
    uint32_t ai_enabled;
    uint32_t brake_errors;   /* failed brake commands */
    double pos_m;
    double v_used;
    double v_true;
    double v_permitted;
    double dist_to_target;
    double v_target;
    double d_ebi;
    double e_final;
    double ai_k;
    double first_brake_m;    /* position of the first brake command, -1 if none */
    guard_stats_t guard;
    char weights_hash[12];
} atp_status_t;

typedef struct {
    uint32_t gen;
    uint32_t fault;          /* sensor_fault_t currently injected */
    uint64_t t_ns;
    double pos_m;
    double v_mps;
    double a_mps2;
    double derail_kmh;
    uint32_t derailed;
    uint32_t brake_applied;
    uint32_t restarts;
} sim_status_t;

typedef struct {
    uint32_t gen;
    uint32_t restarts_advisor;
    uint32_t restarts_dmi;
    uint32_t train_sim_exits;
} launcher_status_t;

/* Create (writer) or open read-only (reader). Return 0 or -1 with errno. */
int status_shm_create(atp_status_t **out);
int status_shm_open_ro(const atp_status_t **out);
int sim_shm_create(sim_status_t **out);
int sim_shm_open_ro(const sim_status_t **out);
int launcher_shm_create(launcher_status_t **out);
int launcher_shm_open_ro(const launcher_status_t **out);

/* Writer side: copies src (except its gen) into the shared segment. */
void status_publish(atp_status_t *s, const atp_status_t *src);
void sim_publish(sim_status_t *s, const sim_status_t *src);
void launcher_publish(launcher_status_t *s, const launcher_status_t *src);

/* Reader side: a consistent copy, or -1 if the writer never let go. */
int status_snapshot(const atp_status_t *s, atp_status_t *dst);
int sim_snapshot(const sim_status_t *s, sim_status_t *dst);
int launcher_snapshot(const launcher_status_t *s, launcher_status_t *dst);

#endif
