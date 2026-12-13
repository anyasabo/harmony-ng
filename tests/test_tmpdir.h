/* A temp folder for each test run, made and removed without a shell.
 *
 * test_tmpdir() makes a new folder under ${TMPDIR:-/tmp}. test_rmtree() removes a folder and all
 * that it holds. Two tests, or two copies of one test, can then run at the same time and do not
 * remove the files of the other. A system("rm -rf ...") starts a shell, gives no clear status,
 * and the child inherits the LD_PRELOAD of the mock library.
 *
 * It needs only POSIX.1-2008 calls, which the default feature macros of gcc give. Include it after
 * a header that defines a feature macro, such as bt_fake_btstack.h (_GNU_SOURCE): a feature macro
 * has an effect only before the first system header.
 *
 * test_rmtree() does not use nftw(), for two reasons:
 *   - nftw() walks by path. test_rmtree() removes by folder descriptor, with AT_SYMLINK_NOFOLLOW
 *     and O_NOFOLLOW. Thus a symbolic link that replaces a folder during the walk cannot send it
 *     out of the tree.
 *   - nftw() and FTW_PHYS need _XOPEN_SOURCE 500 or _GNU_SOURCE before the first system header.
 *     Build lines with -include sys/stat.h (tests/suite.d/52-rf-slot-table.sh) include a system
 *     header before the test file, so the test file cannot define the macro in time.
 *
 * test_rmtree() returns 0 for a path that does not exist, as rm -rf does. Thus a wrong path is not
 * an error, and the folder stays. The main cause of a wrong path was a relative TMPDIR and a later
 * chdir(). test_tmpdir() gives an absolute path, which removes that cause. */
#ifndef TEST_TMPDIR_H
#define TEST_TMPDIR_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The longest path that test_tmpdir() gives, without the terminator. The tests give the folder to
 * product code that adds a file name in a char[160] buffer (rf_state.c: rf_migrate_legacy_names_in,
 * the battery cache and the slot version files). The longest file name that it adds is 26
 * characters: "/remote_slot6_version.json" or "/hub_rf_battery_slot6.json". 160 - 1 - 26 = 133.
 * A longer path cuts the product path and gives an unclear failure, so test_tmpdir() refuses it. */
#define TEST_TMPDIR_MAX 133

/* Makes ${TMPDIR:-/tmp}/hng_<tag>_XXXXXX and writes its absolute path to buf. The path is absolute
 * also for a relative TMPDIR, so a later chdir() does not change the folder that it names.
 * Returns 0, or -1 with errno set. If the path is longer than TEST_TMPDIR_MAX, it removes the
 * folder, writes the reason to stderr and sets ENAMETOOLONG. */
static inline int test_tmpdir(char *buf, size_t n, const char *tag) {
    const char *base = getenv("TMPDIR");
    if (!base || !base[0]) base = "/tmp";
    char made[PATH_MAX], abs[PATH_MAX];
    int len = snprintf(made, sizeof(made), "%s/hng_%s_XXXXXX", base, tag);
    if (len < 0 || (size_t)len >= sizeof(made)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (!mkdtemp(made)) return -1;
    if (!realpath(made, abs)) {
        int err = errno;
        rmdir(made);
        errno = err;
        return -1;
    }
    size_t alen = strlen(abs), max = n - 1 < TEST_TMPDIR_MAX ? n - 1 : TEST_TMPDIR_MAX;
    if (alen > max) {
        fprintf(stderr, "test_tmpdir: %s has %zu characters, the limit is %zu: set a shorter TMPDIR\n", abs, alen, max);
        rmdir(abs);
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(buf, abs, alen + 1);
    return 0;
}

/* Makes path and its missing parents (mkdir -p). Returns 0, or -1 with errno set. */
static inline int test_mkdirs(const char *path, mode_t mode) {
    char buf[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) {
        errno = len ? ENAMETOOLONG : EINVAL;
        return -1;
    }
    memcpy(buf, path, len + 1);
    for (char *p = buf + 1; ; p++) {
        if (*p != '/' && *p != '\0') continue;
        char c = *p;
        *p = '\0';
        if (mkdir(buf, mode) != 0 && errno != EEXIST) return -1;
        *p = c;
        if (c == '\0') return 0;
    }
}

/* Removes name in the folder dirfd, and all that it holds if it is a folder. */
static inline int test_rmtree_at(int dirfd, const char *name) {
    struct stat st;
    if (fstatat(dirfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(dirfd, name, 0);
    int fd = openat(dirfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    DIR *d = fdopendir(fd);
    if (!d) {
        close(fd);
        return -1;
    }
    int rc = 0;
    struct dirent *e;
    while (rc == 0 && (errno = 0, e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) rc = test_rmtree_at(fd, e->d_name);
    }
    int err = errno; /* of the failed call, or of readdir(): 0 at the end of the folder */
    closedir(d);
    if (rc != 0 || err != 0) {
        errno = err;
        return -1;
    }
    return unlinkat(dirfd, name, AT_REMOVEDIR);
}

/* Removes path and all that it holds, without following symbolic links (rm -rf). A path that does
 * not exist is not an error. Refuses an empty path and "/" (EINVAL).
 * Returns 0, or -1 with errno set. */
static inline int test_rmtree(const char *path) {
    if (!path || !path[0] || path[strspn(path, "/")] == '\0') {
        errno = EINVAL;
        return -1;
    }
    struct stat st;
    if (fstatat(AT_FDCWD, path, &st, AT_SYMLINK_NOFOLLOW) != 0) return errno == ENOENT ? 0 : -1;
    return test_rmtree_at(AT_FDCWD, path);
}

/* Some product sources join a path macro (TEST_DIR, HUB_BTSTACK_SOCK, NET_SYSFS) to other string
 * literals. Thus the macro cannot hold a folder that the test makes at run time. Such a test sets
 * the macro to a relative path and works in its own folder:
 *   test_enter_tmpdir() makes the folder as test_tmpdir() does and changes into it.
 *   test_leave_tmpdir() changes to "/" and removes the folder. Then no relative path names a
 *   removed folder.
 * Two copies of the test then do not use the same files. Each returns 0, or -1 with errno set. */
static inline int test_enter_tmpdir(char *buf, size_t n, const char *tag) {
    if (test_tmpdir(buf, n, tag) != 0) return -1;
    if (chdir(buf) != 0) {
        int err = errno;
        test_rmtree(buf);
        errno = err;
        return -1;
    }
    return 0;
}

static inline int test_leave_tmpdir(const char *dir) {
    if (chdir("/") != 0) return -1;
    return test_rmtree(dir);
}

#endif
