/* Toolchain smoke test: prints the OS name, release and machine it runs on. */
#include <stdio.h>
#include <sys/utsname.h>

int main(void)
{
    struct utsname info;

    if (uname(&info) != 0) {
        perror("uname");
        return 1;
    }
    printf("hello from %s %s %s\n", info.sysname, info.release, info.machine);
    return 0;
}
