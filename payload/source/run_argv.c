/* Runs a program without a shell: fork() and exec with an argv, a time limit and an optional
 * size limit (run_argv.h). */
#define _GNU_SOURCE
#include "run_argv.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint64_t run_ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* The search path when PATH is unset or empty. execvp() is not used: with PATH unset, uClibc-ng
 * searches ":/bin:/usr/bin" (the current folder first, no /sbin) and glibc "/bin:/usr/bin". The
 * boot scripts of the remote set PATH=/data:/bin:/sbin:/usr/bin:/usr/sbin (remote/rcS.local,
 * remote/init.sh): this is that list without /data. */
#define RUN_DEFAULT_PATH "/bin:/sbin:/usr/bin:/usr/sbin"

/* In the child after fork(): runs argv[0], or exits with status 127 when it cannot. A name
 * without a '/' is looked up in path (the PATH of the parent, read before fork()), like a shell
 * does, with two differences: an empty entry (the current folder for a shell) is skipped, and a
 * file without "#!" is not given to /bin/sh. Only async-signal-safe calls and string functions
 * here (the parent can have threads): no malloc, no getenv. noinline: the name buffer is on the
 * stack of the child only, not in the frame of the caller. */
static __attribute__((noinline)) void run_exec(char *const argv[], const char *path) {
    const char *name = argv[0];
    if (strchr(name, '/')) {
        execv(name, argv);
        _exit(127);
    }
    if (!path || !path[0]) path = RUN_DEFAULT_PATH;
    size_t name_len = strlen(name);
    char full[512];
    for (const char *dir = path;;) {
        const char *end = strchr(dir, ':');
        if (!end) end = dir + strlen(dir);
        size_t dir_len = (size_t)(end - dir);
        if (dir_len > 0 && dir_len + 1 + name_len < sizeof(full)) {
            memcpy(full, dir, dir_len);
            full[dir_len] = '/';
            memcpy(full + dir_len + 1, name, name_len + 1);
            execv(full, argv);
        }
        if (!*end) break;
        dir = end + 1;
    }
    _exit(127);
}

/* In the child after fork(): stdin and stderr on /dev/null, stdout on out_fd (or /dev/null). The
 * parent can run with a standard descriptor closed, and then out_fd or the /dev/null descriptor
 * can be 0, 1 or 2: each is first moved above 2, so that no dup2() below overwrites it. dup2()
 * also clears FD_CLOEXEC on 0, 1 and 2 (dup2(fd, fd) does not: one more reason to move them). */
static void run_child_stdio(int out_fd) {
    if (out_fd >= 0 && out_fd <= 2 && (out_fd = fcntl(out_fd, F_DUPFD, 3)) < 0) _exit(127);
    int nul = open("/dev/null", O_RDWR);
    if (nul >= 0 && nul <= 2) nul = fcntl(nul, F_DUPFD, 3);
    if (nul >= 0) {
        dup2(nul, 0);
        dup2(nul, 2);
    }
    if (out_fd >= 0) dup2(out_fd, 1);
    else if (nul >= 0) dup2(nul, 1);
    if (nul >= 0) close(nul);
    if (out_fd >= 0) close(out_fd);
}

/* Runs argv[0] with the given arguments without a shell, stdin and stderr on /dev/null, stdout on
 * out_fd (or /dev/null), and waits for it, looking at the size of watch_path every 50 ms. */
int run_argv_to_fd(char *const argv[], int out_fd, const char *watch_path, long max_bytes, unsigned int max_ms) {
    if (!argv || !argv[0]) return -1;
    const char *path = getenv("PATH");
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        run_child_stdio(out_fd);
        run_exec(argv, path);
    }
    uint64_t start = run_ms_now();
    for (;;) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        /* ECHILD: the child is not ours to wait for any more. It has ended and something else
         * reaped it (SIGCHLD set to SIG_IGN, or a waitpid(-1) on another thread), so its status
         * is lost. No kill(): its pid can belong to another process by now. */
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

int run_argv_limited(char *const argv[], const char *watch_path, long max_bytes, unsigned int max_ms) {
    return run_argv_to_fd(argv, -1, watch_path, max_bytes, max_ms);
}

int run_argv_capture(char *const argv[], char *buf, size_t size, unsigned int max_ms) {
    if (!buf || size == 0) return -1;
    buf[0] = '\0';
    if (!argv || !argv[0]) return -1;
    int p[2];
    if (pipe(p) != 0) return -1;
    const char *path = getenv("PATH");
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
        run_child_stdio(p[1]);
        run_exec(argv, path);
    }
    close(p[1]);
    size_t have = 0;
    int status = 0, exited = 0, lost = 0, eof = 0, timed_out = 0;
    uint64_t start = run_ms_now();
    for (;;) {
        if (!exited) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) exited = 1;
            /* reaped by something else: ended, status lost (see run_argv_to_fd) */
            else if (w < 0 && errno == ECHILD) exited = lost = 1;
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
    return (exited && !lost && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
}
