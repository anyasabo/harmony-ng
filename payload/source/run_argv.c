/* Runs a program without a shell: fork() and execv() with an argv, a time limit and an optional
 * size limit (run_argv.h). */
#define _GNU_SOURCE
#include "run_argv.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint64_t run_ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* Runs argv[0] with the given arguments without a shell, stdin/stdout/stderr on /dev/null, and
 * waits for it, looking at the size of watch_path every 50 ms. */
int run_argv_limited(char *const argv[], const char *watch_path, long max_bytes, unsigned int max_ms) {
    if (!argv || !argv[0]) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 1);
            dup2(nul, 2);
            if (nul > 2) close(nul);
        }
        execv(argv[0], argv);
        _exit(127);
    }
    uint64_t start = run_ms_now();
    for (;;) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r < 0 && errno != EINTR) return -1;
        struct stat st;
        int too_big = watch_path && stat(watch_path, &st) == 0 && st.st_size > max_bytes;
        if (r == pid) {
            if (too_big) return RUN_TOO_BIG;
            return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
        int verdict = too_big ? RUN_TOO_BIG : (run_ms_now() - start > max_ms) ? RUN_TOO_SLOW : 0;
        if (verdict) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            return verdict;
        }
        usleep(50000);
    }
}

int run_argv_capture(char *const argv[], char *buf, size_t size, unsigned int max_ms) {
    if (!buf || size == 0) return -1;
    buf[0] = '\0';
    if (!argv || !argv[0]) return -1;
    int p[2];
    if (pipe(p) != 0) return -1;
    /* no other program the daemon starts may keep the write end (the read would not end) */
    fcntl(p[0], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid < 0) {
        close(p[0]);
        close(p[1]);
        return -1;
    }
    if (pid == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) {
            dup2(nul, 0);
            dup2(nul, 2);
        }
        dup2(p[1], 1);
        execv(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    size_t have = 0;
    int status = 0, exited = 0, eof = 0, timed_out = 0;
    uint64_t start = run_ms_now();
    for (;;) {
        if (!exited) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid || (w < 0 && errno == ECHILD)) exited = 1;
        }
        if (exited && eof) break;
        uint64_t spent = run_ms_now() - start;
        if (spent >= max_ms) {
            timed_out = !exited;
            break;
        }
        int wait_ms = (max_ms - spent) < 20 ? (int)(max_ms - spent) : 20;
        if (eof) {
            usleep((useconds_t)wait_ms * 1000);
            continue;
        }
        struct pollfd pfd = { .fd = p[0], .events = POLLIN };
        int r = poll(&pfd, 1, wait_ms);
        if (r > 0) {
            char drop[512];
            size_t room = size - 1 - have;
            ssize_t n = room ? read(p[0], buf + have, room) : read(p[0], drop, sizeof(drop));
            if (n > 0 && room) have += (size_t)n;
            else if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN)) eof = 1;
        } else if (r == 0 && exited) {
            break; /* it has ended and nothing more came: a program it started holds the pipe */
        } else if (r < 0 && errno != EINTR) {
            eof = 1;
        }
    }
    buf[have] = '\0';
    close(p[0]);
    if (timed_out) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        return RUN_TOO_SLOW;
    }
    return (exited && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
}
