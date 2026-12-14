#include "track.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define KMH_TO_MPS (1.0 / 3.6)

/* sscanf accepts "nan" and "inf", and a NaN fails every comparison, so
 * each value is checked to be finite before its range is checked. */
static int limit_ok(double kmh)
{
    return isfinite(kmh) && kmh > 0.0 && kmh <= TRACK_MAX_LIMIT_KMH;
}

static int parse_line(track_t *t, const char *line)
{
    char kind[16];
    double a, b, c, d, e;

    if (sscanf(line, "%15s", kind) != 1 || kind[0] == '#') {
        return 0; /* blank or comment */
    }
    if (strcmp(kind, "seg") == 0) {
        if (t->nseg >= TRACK_MAX_SEG ||
            sscanf(line, "%*s %lf %lf %lf %lf %lf", &a, &b, &c, &d, &e) != 5 || !isfinite(a) ||
            !isfinite(b) || !(b > a) || !limit_ok(c) || !isfinite(d) ||
            fabs(d) > TRACK_MAX_GRADIENT_PERMILLE || !isfinite(e)) {
            return -1;
        }
        segment_t *s = &t->seg[t->nseg++];
        s->start_m = a;
        s->end_m = b;
        s->limit_mps = c * KMH_TO_MPS;
        s->gradient_permille = d;
        s->is_curve = (e != 0.0);
        return 0;
    }
    if (strcmp(kind, "balise") == 0) {
        if (t->nbal >= TRACK_MAX_BAL || sscanf(line, "%*s %lf %lf", &a, &b) != 2 || !isfinite(a) ||
            !limit_ok(b)) {
            return -1;
        }
        t->bal[t->nbal].pos_m = a;
        t->bal[t->nbal].check_limit_mps = b * KMH_TO_MPS;
        t->nbal++;
        return 0;
    }
    if (strcmp(kind, "driver") == 0) {
        if (sscanf(line, "%*s %lf %lf %lf %lf", &a, &b, &c, &d) != 4 || !isfinite(a) || !isfinite(b) ||
            !isfinite(c) || !isfinite(d)) {
            return -1;
        }
        t->driver.start_m = a;
        t->driver.start_mps = b * KMH_TO_MPS;
        t->driver.cruise_mps = c * KMH_TO_MPS;
        t->driver.brake_at_m = d;
        return 0;
    }
    if (strcmp(kind, "end") == 0) {
        return sscanf(line, "%*s %lf", &t->end_m) == 1 && isfinite(t->end_m) ? 0 : -1;
    }
    return -1;
}

/* Segments must start at 0, be contiguous and finish exactly at the end.
 * Balises must lie on the line in ascending order: the legacy check walks
 * them in file order. */
static int validate(const track_t *t)
{
    if (t->nseg == 0 || t->seg[0].start_m != 0.0) {
        return -1;
    }
    for (int i = 1; i < t->nseg; i++) {
        if (t->seg[i].start_m != t->seg[i - 1].end_m) {
            return -1;
        }
    }
    if (t->seg[t->nseg - 1].end_m != t->end_m) {
        return -1;
    }
    for (int i = 0; i < t->nbal; i++) {
        double pos = t->bal[i].pos_m;
        if (pos < 0.0 || pos > t->end_m || (i > 0 && pos <= t->bal[i - 1].pos_m)) {
            return -1;
        }
    }
    return 0;
}

int track_load(const char *path, track_t *out)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    out->end_m = -1.0;

    char line[256];
    int rc = 0;
    while (rc == 0 && fgets(line, sizeof(line), f) != NULL) {
        rc = parse_line(out, line);
    }
    fclose(f);
    if (rc != 0) {
        return -1;
    }
    return validate(out);
}

const segment_t *track_segment_at(const track_t *t, double pos_m)
{
    for (int i = 0; i < t->nseg; i++) {
        if (pos_m >= t->seg[i].start_m && pos_m < t->seg[i].end_m) {
            return &t->seg[i];
        }
    }
    return NULL;
}

int track_targets(const track_t *t, double pos_m, double horizon_m, target_t *out, int max)
{
    const segment_t *cur = track_segment_at(t, pos_m);
    double cur_limit = cur != NULL ? cur->limit_mps : 0.0;
    int n = 0;

    for (int i = 0; i < t->nseg && n < max; i++) {
        const segment_t *s = &t->seg[i];
        if (s->start_m > pos_m && s->start_m <= pos_m + horizon_m && s->limit_mps < cur_limit) {
            out[n].pos_m = s->start_m;
            out[n].v_mps = s->limit_mps;
            n++;
        }
    }
    if (n < max && t->end_m > pos_m && t->end_m <= pos_m + horizon_m) {
        out[n].pos_m = t->end_m;
        out[n].v_mps = 0.0;
        n++;
    }
    return n;
}
