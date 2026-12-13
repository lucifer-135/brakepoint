/* Minimal host test harness: no dependencies, one binary per test file. */
#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <stdio.h>

static int check_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "  %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            check_failures++;                                                \
        }                                                                    \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                \
    do {                                                                     \
        double check_a_ = (a), check_b_ = (b);                               \
        if (!(fabs(check_a_ - check_b_) <= (tol))) {                         \
            fprintf(stderr, "  %s:%d: %s = %.6f, expected %.6f +- %g\n",     \
                    __FILE__, __LINE__, #a, check_a_, check_b_, (double)(tol)); \
            check_failures++;                                                \
        }                                                                    \
    } while (0)

#define RUN(test)                                                            \
    do {                                                                     \
        int check_before_ = check_failures;                                  \
        test();                                                              \
        printf("%s %s\n", check_failures == check_before_ ? "PASS" : "FAIL", #test); \
    } while (0)

#define CHECK_DONE() (check_failures ? 1 : 0)

#endif
