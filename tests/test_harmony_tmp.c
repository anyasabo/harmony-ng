/* payload/source/harmony_tmp.h: the product build always gives /tmp/NAME and does not read
 * HARMONY_TEST_TMP_DIR; the test build (TEST_HARNESS) gives HARMONY_TEST_TMP_DIR/NAME, or
 * /tmp/NAME when it is unset or empty. A path that does not fit in the buffer stops the program
 * (a cut path would be another file). tests/suite.d/26-unit-tests-b.sh builds this file twice:
 * with and without -DTEST_HARNESS. */
#include "harmony_tmp.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures;

static void check(int ok, const char *what, const char *got) {
    printf("  %s %s%s%s\n", ok ? "PASS" : "FAIL", what, ok ? "" : ": ", ok ? "" : got);
    if (!ok) failures++;
}

static const char *path_of(const char *name) {
    static char buf[HARMONY_TMP_PATH_MAX];
    return harmony_tmp_path(buf, sizeof(buf), name);
}

int main(void) {
#ifdef TEST_HARNESS
    const char *build = "test build";
#else
    const char *build = "product build";
#endif
    printf("[-] harmony_tmp.h, %s\n", build);
    unsetenv("HARMONY_TEST_TMP_DIR");
    check(strcmp(path_of("activity_target"), "/tmp/activity_target") == 0, "unset: /tmp/NAME", path_of("activity_target"));
    setenv("HARMONY_TEST_TMP_DIR", "", 1);
    check(strcmp(path_of("activity_target"), "/tmp/activity_target") == 0, "empty: /tmp/NAME", path_of("activity_target"));
    setenv("HARMONY_TEST_TMP_DIR", "/run/t1", 1);
#ifdef TEST_HARNESS
    check(strcmp(path_of("activity_target"), "/run/t1/activity_target") == 0, "set: its folder", path_of("activity_target"));
#else
    check(strcmp(path_of("activity_target"), "/tmp/activity_target") == 0, "set: ignored, /tmp/NAME", path_of("activity_target"));
#endif

    /* too long for the buffer: abort() in a child, never a cut path */
    pid_t pid = fork();
    if (pid == 0) {
        char small[12];
        harmony_tmp_path(small, sizeof(small), "activity_target");
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT, "a path longer than the buffer aborts", "the program went on");

    if (failures) {
        printf("[-] test_harmony_tmp (%s): %d FAILED\n", build, failures);
        return 1;
    }
    printf("[+] test_harmony_tmp (%s) passed\n", build);
    return 0;
}
