// SPDX-License-Identifier: GPL-3.0-or-later
// This CI-only program and its marker library are both built from this tree.
// Only the fixed self-test app is launched. No stock application is involved.
#include <spawn.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
static char self_path[] = "/Applications/AsterSelfTest.app/SelfTest";
int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "child")) {
        const char *marker = getenv("ASTER_SELFTEST_MARKER");
        printf("Aster self-test module=%s\n", marker ? marker : "absent");
        fflush(stdout);
        return marker && !strcmp(marker, "loaded") ? 42 : 0;
    }
    if (argc != 2 || (strcmp(argv[1], "enabled") && strcmp(argv[1], "disabled") &&
                      strcmp(argv[1], "safe"))) return 2;
    if (getenv("ASTER_SELFTEST_MARKER")) return 3;
    if (!strcmp(argv[1], "safe") && setenv("_SafeMode", "1", 1)) return 4;
    char *args[] = {self_path, "child", NULL};
    pid_t pid = -1;
    int rc = posix_spawn(&pid, self_path, NULL, NULL, args, environ);
    if (rc) { fprintf(stderr,"Self-test spawn failed %d\n",rc); return 5; }
    int status;
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return 6;
    int expected = !strcmp(argv[1], "enabled") ? 42 : 0;
    printf("Requested %s, child marker status %d, expected %d\n", argv[1], WEXITSTATUS(status), expected);
    if (WEXITSTATUS(status) != expected) return 7;
    puts("Aster self-test passed");
    return 0;
}
