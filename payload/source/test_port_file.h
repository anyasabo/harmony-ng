/*
 * Test builds only (TEST_HARNESS): the ports a test process listens on, for a test that started it
 * with port 0 (the kernel chooses a free port, so tests that run at the same time never collide).
 *
 * The process writes one small JSON object, e.g. {"http": 41234, "legacy": 41235}, to PATH.tmp
 * and renames it to PATH: a reader sees the old file or the new one, never a partial file.
 * tests/hub_harness.py reads it (read_port_file).
 */
#ifndef TEST_PORT_FILE_H
#define TEST_PORT_FILE_H

#ifdef TEST_HARNESS

#include <stdio.h>
#include <string.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* The local port of a bound socket; 0 when fd is not a bound IPv4 socket */
static inline int test_port_of_fd(int fd) {
    struct sockaddr_in sin;
    socklen_t len = sizeof(sin);
    if (fd < 0 || getsockname(fd, (struct sockaddr *)&sin, &len) != 0 || sin.sin_family != AF_INET) return 0;
    return ntohs(sin.sin_port);
}

/* Write {"names[0]": ports[0], ...} to path; a port of 0 (not bound yet) is left out. 0 on success. */
static inline int test_port_file_write(const char *path, const char *const *names, const int *ports, int n) {
    char tmp[512];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return -1;
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    const char *sep = "";
    fputc('{', f);
    for (int i = 0; i < n; i++) {
        if (ports[i] <= 0) continue;
        fprintf(f, "%s\"%s\": %d", sep, names[i], ports[i]);
        sep = ", ";
    }
    fputs("}\n", f);
    if (fclose(f) != 0 || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

#endif /* TEST_HARNESS */
#endif /* TEST_PORT_FILE_H */
