#include "check.h"
#include "track.h"

#include <stdio.h>

static const char *write_temp(const char *text)
{
    static char path[] = "build/host/tmp_track.trk";
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        return NULL;
    }
    fputs(text, f);
    fclose(f);
    return path;
}

static void test_track_loads_santiago(void)
{
    track_t t;
    CHECK(track_load("scenarios/santiago.trk", &t) == 0);
    CHECK(t.nseg == 3);
    CHECK(t.seg[1].is_curve == 1);
    CHECK_NEAR(t.seg[1].limit_mps, 80.0 / 3.6, 0.001);
    CHECK_NEAR(t.driver.start_mps, 195.0 / 3.6, 0.001);
    CHECK_NEAR(t.driver.brake_at_m, 3750.0, 0.001);
    CHECK(t.nbal == 2);
}

static void test_track_rejects_missing_file(void)
{
    track_t t;
    CHECK(track_load("scenarios/does_not_exist.trk", &t) == -1);
}

static void test_track_rejects_gap(void)
{
    track_t t;
    const char *path = write_temp("seg 0 100 80 0 0\nseg 200 300 80 0 0\nend 300\n");
    CHECK(path != NULL);
    CHECK(track_load(path, &t) == -1);
}

static void test_track_rejects_unknown_keyword(void)
{
    track_t t;
    const char *path = write_temp("seg 0 100 80 0 0\nsignal 50\nend 100\n");
    CHECK(path != NULL);
    CHECK(track_load(path, &t) == -1);
}

static void test_track_targets(void)
{
    track_t t;
    target_t tg[8];
    CHECK(track_load("scenarios/santiago.trk", &t) == 0);
    int n = track_targets(&t, 0.0, 5000.0, tg, 8);
    CHECK(n >= 1);
    CHECK_NEAR(tg[0].pos_m, 4000.0, 0.001);
    CHECK_NEAR(tg[0].v_mps, 80.0 / 3.6, 0.001);
}

static void test_track_end_is_target(void)
{
    track_t t;
    target_t tg[8];
    CHECK(track_load("scenarios/santiago.trk", &t) == 0);
    int n = track_targets(&t, 4500.0, 8000.0, tg, 8);
    CHECK(n == 1);
    CHECK_NEAR(tg[0].pos_m, 6000.0, 0.001);
    CHECK_NEAR(tg[0].v_mps, 0.0, 0.001);
}

static void test_segment_at(void)
{
    track_t t;
    CHECK(track_load("scenarios/santiago.trk", &t) == 0);
    const segment_t *s = track_segment_at(&t, 4100.0);
    CHECK(s != NULL && s->is_curve == 1);
    CHECK(track_segment_at(&t, 6500.0) == NULL);
}

int main(void)
{
    RUN(test_track_loads_santiago);
    RUN(test_track_rejects_missing_file);
    RUN(test_track_rejects_gap);
    RUN(test_track_rejects_unknown_keyword);
    RUN(test_track_targets);
    RUN(test_track_end_is_target);
    RUN(test_segment_at);
    return CHECK_DONE();
}
