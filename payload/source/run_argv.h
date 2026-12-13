#ifndef RUN_ARGV_H
#define RUN_ARGV_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Runs argv[0] without a shell and waits for it, but kills it as soon as watch_path is larger
 * than max_bytes or max_ms have passed. Returns the exit status, -1 when it could not run,
 * RUN_TOO_BIG or RUN_TOO_SLOW. */
#define RUN_TOO_BIG (-2)
#define RUN_TOO_SLOW (-3)
int run_argv_limited(char *const argv[], const char *watch_path, long max_bytes, unsigned int max_ms);
/* Runs argv[0] without a shell (stdin and stderr on /dev/null) and keeps what it writes to
 * stdout in buf (at most size - 1 bytes, always terminated; the rest is read and dropped). A
 * program still running after max_ms is killed and buf keeps what came before. Returns the exit
 * status, -1 when it could not run, or RUN_TOO_SLOW. */
int run_argv_capture(char *const argv[], char *buf, size_t size, unsigned int max_ms);

#ifdef __cplusplus
}
#endif

#endif /* RUN_ARGV_H */
