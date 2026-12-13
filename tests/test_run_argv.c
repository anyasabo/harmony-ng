/* run_argv_limited(), run_argv_to_fd() and run_argv_capture() (payload/source/run_argv.c): exit
 * status, PATH lookup, time and size limits, stdout to a file or a buffer.
 * Build: gcc -Wall -Wextra -O2 -Ipayload/source tests/test_run_argv.c payload/source/run_argv.c */
#include "run_argv.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int g_failures;
#define CHECK(cond, msg)                                         \
    do {                                                         \
        if (!(cond)) {                                           \
            g_failures++;                                        \
            printf("  FAIL %s (line %d)\n", msg, __LINE__);      \
        } else {                                                 \
            printf("  PASS %s\n", msg);                          \
        }                                                        \
    } while (0)

static long ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int file_is(const char *path, const char *text) {
    char buf[256];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n < 0) return 0;
    buf[n] = '\0';
    return strcmp(buf, text) == 0;
}

static int is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* In a child process with stdin and stdout closed (the pipe of run_argv_capture() gets fds 0
 * and 1): exits 0 when the output arrives */
static int capture_with_stdio_closed(void) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        close(0);
        close(1);
        char buf[64];
        char *t_echo[] = { "echo", "hello", NULL };
        _exit(run_argv_capture(t_echo, buf, sizeof(buf), 5000) == 0 && strcmp(buf, "hello\n") == 0 ? 0 : 1);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(void) {
    char dir[] = "/tmp/hng_run_argv_XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 1;
    }
    char out_path[128], big_path[128], tool_path[128];
    snprintf(out_path, sizeof(out_path), "%s/out", dir);
    snprintf(big_path, sizeof(big_path), "%s/big", dir);
    snprintf(tool_path, sizeof(tool_path), "%s/hng_tool", dir);

    printf("[*] exit status and PATH lookup\n");
    char *t_abs[] = { "/bin/sh", "-c", "exit 0", NULL };
    CHECK(run_argv_limited(t_abs, NULL, 0, 5000) == 0, "a path: exit status 0");
    char *t_name[] = { "sh", "-c", "exit 3", NULL };
    CHECK(run_argv_limited(t_name, NULL, 0, 5000) == 3, "a name is looked up in PATH: exit status 3");
    char *t_missing_abs[] = { "/nonexistent/hng_tool", NULL };
    CHECK(run_argv_limited(t_missing_abs, NULL, 0, 5000) == 127, "a path that does not exist: 127");
    char *t_missing_name[] = { "hng_no_such_tool", NULL };
    CHECK(run_argv_limited(t_missing_name, NULL, 0, 5000) == 127, "a name not in PATH: 127");
    char *t_killed[] = { "/bin/sh", "-c", "kill -9 $$", NULL };
    CHECK(run_argv_limited(t_killed, NULL, 0, 5000) == -1, "ended by a signal: -1");
    char *t_none[] = { NULL };
    CHECK(run_argv_limited(t_none, NULL, 0, 5000) == -1, "no argv[0]: -1");

    /* only the PATH of this process: a program in a folder put first in PATH */
    FILE *f = fopen(tool_path, "w");
    CHECK(f && fputs("#!/bin/sh\nexit 7\n", f) >= 0 && fclose(f) == 0 && chmod(tool_path, 0755) == 0, "test tool written");
    const char *old_path = getenv("PATH");
    char *saved = strdup(old_path ? old_path : "/bin:/usr/bin");
    char new_path[4096];
    snprintf(new_path, sizeof(new_path), "%s:%s", dir, saved);
    setenv("PATH", new_path, 1);
    char *t_tool[] = { "hng_tool", NULL };
    CHECK(run_argv_limited(t_tool, NULL, 0, 5000) == 7, "a name found in a folder of PATH");
    setenv("PATH", saved, 1);
    CHECK(run_argv_limited(t_tool, NULL, 0, 5000) == 127, "not found once the folder is out of PATH");

    /* PATH unset, empty or with an empty entry: the current folder is never searched */
    char cwd[4096];
    CHECK(getcwd(cwd, sizeof(cwd)) != NULL && chdir(dir) == 0, "into the folder of the test tool");
    setenv("PATH", ":/nonexistent", 1);
    CHECK(run_argv_limited(t_tool, NULL, 0, 5000) == 127, "an empty PATH entry is not the current folder");
    setenv("PATH", "", 1);
    CHECK(run_argv_limited(t_tool, NULL, 0, 5000) == 127, "PATH empty: the current folder is not searched");
    unsetenv("PATH");
    CHECK(run_argv_limited(t_tool, NULL, 0, 5000) == 127, "PATH unset: the current folder is not searched");
    CHECK(run_argv_limited(t_name, NULL, 0, 5000) == 3, "PATH unset: sh is found in the default folders");
    /* nologin exits 1: found in /sbin or /usr/sbin, which execvp() does not search without PATH */
    if ((is_file("/sbin/nologin") || is_file("/usr/sbin/nologin")) && !is_file("/bin/nologin") &&
        !is_file("/usr/bin/nologin")) {
        char *t_sbin[] = { "nologin", NULL };
        CHECK(run_argv_limited(t_sbin, NULL, 0, 5000) == 1, "PATH unset: /sbin and /usr/sbin are searched");
    } else {
        printf("  SKIP no nologin in /sbin or /usr/sbin only\n");
    }
    setenv("PATH", saved, 1);
    CHECK(chdir(cwd) == 0, "back to the folder of before");
    free(saved);

    printf("[*] limits\n");
    char *t_slow[] = { "sleep", "5", NULL };
    long t0 = ms_now();
    CHECK(run_argv_limited(t_slow, NULL, 0, 200) == RUN_TOO_SLOW, "still running after max_ms: RUN_TOO_SLOW");
    CHECK(ms_now() - t0 < 2000, "and killed at once (not after 5 s)");
    int slow_fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    t0 = ms_now();
    CHECK(slow_fd >= 0 && run_argv_to_fd(t_slow, slow_fd, NULL, 0, 200) == RUN_TOO_SLOW && ms_now() - t0 < 2000,
          "run_argv_to_fd: killed after max_ms, RUN_TOO_SLOW");
    if (slow_fd >= 0) close(slow_fd);
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "while :; do echo xxxxxxxxxxxxxxxx; done > '%s'", big_path);
    char *t_big[] = { "/bin/sh", "-c", cmd, NULL };
    CHECK(run_argv_limited(t_big, big_path, 4096, 10000) == RUN_TOO_BIG, "watch_path past max_bytes: RUN_TOO_BIG");

    printf("[*] stdout\n");
    int fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    char *t_echo[] = { "echo", "hello", NULL };
    CHECK(fd >= 0 && run_argv_to_fd(t_echo, fd, NULL, 0, 5000) == 0, "run_argv_to_fd: exit status 0");
    CHECK(fd >= 0 && close(fd) == 0 && file_is(out_path, "hello\n"), "stdout went to the file");
    char *t_stderr[] = { "/bin/sh", "-c", "echo to_stderr >&2; echo to_stdout", NULL };
    fd = open(out_path, O_WRONLY | O_TRUNC | O_CLOEXEC);
    CHECK(fd >= 0 && run_argv_to_fd(t_stderr, fd, NULL, 0, 5000) == 0 && close(fd) == 0 &&
          file_is(out_path, "to_stdout\n"), "stderr does not go to the file");
    fd = open(out_path, O_WRONLY | O_TRUNC | O_CLOEXEC);
    CHECK(fd >= 0 && run_argv_limited(t_echo, NULL, 0, 5000) == 0 && close(fd) == 0 && file_is(out_path, ""),
          "run_argv_limited: stdout on /dev/null");
    char buf[64];
    CHECK(run_argv_capture(t_echo, buf, sizeof(buf), 5000) == 0 && strcmp(buf, "hello\n") == 0,
          "run_argv_capture: a name looked up in PATH, stdout in the buffer");

    /* stdin closed: the output file gets fd 0, and the /dev/null of the child must not replace it */
    close(0);
    fd = open(out_path, O_WRONLY | O_TRUNC | O_CLOEXEC);
    CHECK(fd == 0, "with stdin closed the output file is fd 0");
    CHECK(fd >= 0 && run_argv_to_fd(t_echo, fd, NULL, 0, 5000) == 0 && close(fd) == 0 && file_is(out_path, "hello\n"),
          "run_argv_to_fd: stdout to fd 0 arrives in the file");
    CHECK(open("/dev/null", O_RDONLY) == 0, "stdin back on /dev/null");
    CHECK(capture_with_stdio_closed(), "run_argv_capture with stdin and stdout closed: the output arrives");

    printf("[*] SIGCHLD ignored: the child is reaped by the kernel, its status is lost\n");
    signal(SIGCHLD, SIG_IGN);
    char *t_false[] = { "/bin/sh", "-c", "exit 1", NULL };
    CHECK(run_argv_limited(t_false, NULL, 0, 5000) == -1, "run_argv_limited: -1, not an exit status");
    CHECK(run_argv_capture(t_false, buf, sizeof(buf), 5000) == -1, "run_argv_capture: -1, not exit status 0");
    signal(SIGCHLD, SIG_DFL);

    unlink(out_path);
    unlink(big_path);
    unlink(tool_path);
    rmdir(dir);
    if (g_failures) {
        printf("[-] test_run_argv: %d check(s) failed\n", g_failures);
        return 1;
    }
    printf("[+] test_run_argv: all checks passed\n");
    return 0;
}
