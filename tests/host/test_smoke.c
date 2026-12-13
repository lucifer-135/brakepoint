#include "check.h"

static void test_harness_runs(void)
{
    CHECK(1 + 1 == 2);
}

int main(void)
{
    RUN(test_harness_runs);
    return CHECK_DONE();
}
