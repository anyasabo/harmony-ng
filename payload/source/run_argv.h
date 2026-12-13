#ifndef RUN_ARGV_H
#define RUN_ARGV_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Each function runs argv[0] without a shell. A name without a '/' (for example "tar") is looked
 * up in the folders of PATH, or of "/bin:/sbin:/usr/bin:/usr/sbin" when PATH is unset or empty.
 * Unlike a shell, an empty entry of PATH does not mean the current folder, and a file without
 * "#!" is not run by /bin/sh. A path is run as it is. A program that cannot be started gives exit
 * status 127, as in a shell. If something else reaps the child (SIGCHLD set to SIG_IGN), the
 * status is lost: the result is -1. */

/* Runs argv[0] and waits for it, but kills it as soon as watch_path is larger than max_bytes or
 * max_ms have passed. stdin, stdout and stderr are on /dev/null. Returns the exit status, -1 when
 * it could not run or a signal ended it, RUN_TOO_BIG or RUN_TOO_SLOW. */
#define RUN_TOO_BIG (-2)
#define RUN_TOO_SLOW (-3)
int run_argv_limited(char *const argv[], const char *watch_path, long max_bytes, unsigned int max_ms);
/* run_argv_limited() with stdout on out_fd (a file the caller opened; -1: /dev/null) */
int run_argv_to_fd(char *const argv[], int out_fd, const char *watch_path, long max_bytes, unsigned int max_ms);
/* Runs argv[0] (stdin and stderr on /dev/null) and keeps what it writes to
 * stdout in buf (at most size - 1 bytes, always terminated; the rest is read and dropped). A
 * program still running after max_ms is killed and buf keeps what came before. Returns the exit
 * status, -1 when it could not run, or RUN_TOO_SLOW. */
int run_argv_capture(char *const argv[], char *buf, size_t size, unsigned int max_ms);

#ifdef __cplusplus
}
#endif

#endif /* RUN_ARGV_H */
