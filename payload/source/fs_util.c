/* rm -rf and cp -r without a shell (fs_util.h) */
/* O_DIRECTORY, O_NOFOLLOW and O_CLOEXEC: uClibc-ng 1.0.24 (the 2017.05 toolchain) declares them
 * only with _GNU_SOURCE. A build that puts a system header in first (-include) has its feature
 * macros set already; glibc then declares them by default. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "fs_util.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Keeps the errno of the first failure in *first_err */
static void fs_note(int *first_err) {
    if (*first_err == 0) *first_err = errno ? errno : EIO;
}

static int fs_is_dot(const char *name) {
    return name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'));
}

/* Removes all entries of the folder dirfd (and closes dirfd) */
static void fs_empty_dir(int dirfd, int depth, int *first_err) {
    if (depth >= FS_TREE_MAX_DEPTH) {
        close(dirfd);
        errno = ELOOP;
        fs_note(first_err);
        return;
    }
    DIR *d = fdopendir(dirfd);
    if (!d) {
        fs_note(first_err);
        close(dirfd);
        return;
    }
    for (;;) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) {
            if (errno) fs_note(first_err);
            break;
        }
        if (fs_is_dot(e->d_name)) continue;
        struct stat st;
        if (fstatat(dirfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno != ENOENT) fs_note(first_err);
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            int sub = openat(dirfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub < 0) {
                fs_note(first_err);
                continue;
            }
            fs_empty_dir(sub, depth + 1, first_err);
            if (unlinkat(dirfd, e->d_name, AT_REMOVEDIR) != 0) fs_note(first_err);
        } else if (unlinkat(dirfd, e->d_name, 0) != 0 && errno != ENOENT) {
            fs_note(first_err);
        }
    }
    closedir(d);
}

int fs_rmtree(const char *path) {
    if (!path || !path[0] || path[strspn(path, "/")] == '\0') {
        errno = EINVAL;
        return -1;
    }
    /* The top path with lstat(), unlink(), open() and rmdir(): the mock library of the host tests
     * (tests/mock_hardware) moves /data paths through these calls */
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return (unlink(path) == 0 || errno == ENOENT) ? 0 : -1;
    int first_err = 0;
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    fs_empty_dir(fd, 0, &first_err);
    if (rmdir(path) != 0) fs_note(&first_err);
    if (first_err) {
        errno = first_err;
        return -1;
    }
    return 0;
}

/* The large buffers of the copy (8 KB of data, PATH_MAX for a link target) are in the next two
 * functions, not in the recursive fs_copy_at(): noinline keeps them out of its frame. Each folder
 * level then costs only a small frame (FS_TREE_MAX_DEPTH), and the buffers are on the stack once,
 * below the deepest level. */

/* Copies the data of the open file in to out */
static __attribute__((noinline)) int fs_copy_data(int in, int out) {
    char buf[8192];
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return -1;
        if (n == 0) return 0;
        for (ssize_t off = 0; off < n;) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w < 0 && errno == EINTR) continue;
            if (w < 0) return -1;
            if (w == 0) {
                errno = EIO;
                return -1;
            }
            off += w;
        }
    }
}

/* Copies the symbolic link sname in sdir to the new link dname in ddir */
static __attribute__((noinline)) void fs_copy_link(int sdir, const char *sname, int ddir, const char *dname,
                                                   int *first_err) {
    char target[PATH_MAX];
    ssize_t n = readlinkat(sdir, sname, target, sizeof(target) - 1);
    if (n < 0) {
        fs_note(first_err);
        return;
    }
    target[n] = '\0';
    if (symlinkat(target, ddir, dname) != 0) fs_note(first_err);
}

static void fs_copy_at(int sdir, const char *sname, int ddir, const char *dname, int depth, int *first_err);

/* Copies every entry of the folder sfd into the folder dfd (and closes both) */
static void fs_copy_entries(int sfd, int dfd, int depth, int *first_err) {
    DIR *d = fdopendir(sfd);
    if (!d) {
        fs_note(first_err);
        close(sfd);
        close(dfd);
        return;
    }
    for (;;) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) {
            if (errno) fs_note(first_err);
            break;
        }
        if (!fs_is_dot(e->d_name)) fs_copy_at(sfd, e->d_name, dfd, e->d_name, depth + 1, first_err);
    }
    closedir(d);
    close(dfd);
}

static void fs_copy_at(int sdir, const char *sname, int ddir, const char *dname, int depth, int *first_err) {
    struct stat st;
    if (fstatat(sdir, sname, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        fs_note(first_err);
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        if (depth >= FS_TREE_MAX_DEPTH) {
            errno = ELOOP;
            fs_note(first_err);
            return;
        }
        /* The mode of the source, reduced by the umask as with cp -r. The owner can always write
         * into the copy: a read-only source folder must not stop the copy of its contents. */
        if (mkdirat(ddir, dname, (st.st_mode & 07777) | S_IRWXU) != 0) {
            fs_note(first_err);
            return;
        }
        int sfd = openat(sdir, sname, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (sfd < 0) {
            fs_note(first_err);
            return;
        }
        int dfd = openat(ddir, dname, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dfd < 0) {
            fs_note(first_err);
            close(sfd);
            return;
        }
        fs_copy_entries(sfd, dfd, depth, first_err);
    } else if (S_ISLNK(st.st_mode)) {
        fs_copy_link(sdir, sname, ddir, dname, first_err);
    } else if (S_ISREG(st.st_mode)) {
        int in = openat(sdir, sname, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (in < 0) {
            fs_note(first_err);
            return;
        }
        int out = openat(ddir, dname, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, st.st_mode & 0777);
        if (out < 0) {
            fs_note(first_err);
            close(in);
            return;
        }
        int rc = fs_copy_data(in, out);
        if (rc != 0) fs_note(first_err);
        if (close(out) != 0 && rc == 0) fs_note(first_err);
        close(in);
    } else {
        errno = ENOTSUP;
        fs_note(first_err);
    }
}

int fs_copytree(const char *src, const char *dst) {
    if (!src || !src[0] || !dst || !dst[0]) {
        errno = EINVAL;
        return -1;
    }
    int first_err = 0;
    fs_copy_at(AT_FDCWD, src, AT_FDCWD, dst, 0, &first_err);
    if (first_err) {
        errno = first_err;
        return -1;
    }
    return 0;
}
