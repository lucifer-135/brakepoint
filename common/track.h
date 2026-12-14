/* Track profile: static speed profile, balises and the scripted driver.
 * Loaded from a text file shared by the supervisor and the simulator. */
#ifndef TRACK_H
#define TRACK_H

#define TRACK_MAX_SEG 32
#define TRACK_MAX_BAL 16
/* Speed limits above this are typing errors, not railways. */
#define TRACK_MAX_LIMIT_KMH 500.0
/* The steepest high-speed lines reach about 40 per mille. At -40 the 0.7 m/s^2
 * safe deceleration still leaves about 0.31 m/s^2; much steeper and no
 * braking curve exists. */
#define TRACK_MAX_GRADIENT_PERMILLE 40.0

typedef struct {
    double start_m;
    double end_m;
    double limit_mps;
    double gradient_permille; /* uphill positive */
    int is_curve;
} segment_t;

/* A legacy (ASFA-style) balise: speed is only checked when it is passed. */
typedef struct {
    double pos_m;
    double check_limit_mps;
} balise_t;

/* How the simulated driver behaves: cruise, then brake at a fixed point. */
typedef struct {
    double start_m;
    double start_mps;
    double cruise_mps;
    double brake_at_m;
} driver_plan_t;

typedef struct {
    segment_t seg[TRACK_MAX_SEG];
    int nseg;
    balise_t bal[TRACK_MAX_BAL];
    int nbal;
    driver_plan_t driver;
    double end_m;
} track_t;

/* A point ahead where the permitted speed drops to v_mps. */
typedef struct {
    double pos_m;
    double v_mps;
} target_t;

/* Returns 0 on success, -1 if the file is missing or invalid. A supervisor
 * must refuse to run on an invalid track rather than run unsupervised. */
int track_load(const char *path, track_t *out);

/* Segment containing pos_m, or NULL beyond the end of the track. */
const segment_t *track_segment_at(const track_t *t, double pos_m);

/* Targets within horizon_m ahead of pos_m: every segment start whose limit is
 * lower than the current one, plus the end of track as a stop target.
 * Returns the number written (at most max). */
int track_targets(const track_t *t, double pos_m, double horizon_m, target_t *out, int max);

#endif
