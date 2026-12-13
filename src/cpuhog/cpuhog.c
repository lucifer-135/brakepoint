/* cpuhog: spins the CPU for a number of seconds. Used by fault F11 to load
 * the system at low priority and show the supervisor keeps its deadline. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int main(int argc, char **argv)
{
    int seconds = argc > 1 ? atoi(argv[1]) : 10;
    time_t end = time(NULL) + seconds;
    volatile unsigned long spins = 0;
    while (time(NULL) < end) {
        for (int i = 0; i < 100000; i++) {
            spins++;
        }
    }
    printf("cpuhog: done after %d s\n", seconds);
    return 0;
}
