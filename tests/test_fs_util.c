/* fs_rmtree() and fs_copytree() (payload/source/fs_util.c): rm -rf and cp -r without a shell.
 * Build: gcc -Wall -Wextra -O2 -Ipayload/source tests/test_fs_util.c payload/source/fs_util.c -pthread */
#include "fs_util.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_failures;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            printf("  FAIL %s (line %d, errno %d)\n", msg, __LINE__, errno); \
        } else {                                                           \
            printf("  PASS %s\n", msg);                                    \
        }                                                                  \
    } while (0)

static char g_root[256];

/* g_root/rel */
static const char *at(const char *rel) {
    static char bufs[4][PATH_MAX];
    static int next;
    char *b = bufs[next++ % 4];
    snprintf(b, PATH_MAX, "%s/%s", g_root, rel);
    return b;
}

static void put(const char *rel, const char *text, mode_t mode) {
    int fd = open(at(rel), O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text) || close(fd) != 0) {
        printf("  FAIL cannot write %s\n", at(rel));
        exit(1);
    }
    chmod(at(rel), mode); /* without the umask */
}

static void mkd(const char *rel) {
    if (mkdir(at(rel), 0755) != 0) {
        printf("  FAIL cannot make %s\n", at(rel));
        exit(1);
    }
}

static void lnk(const char *target, const char *rel) {
    if (symlink(target, at(rel)) != 0) {
        printf("  FAIL cannot link %s\n", at(rel));
        exit(1);
    }
}

static int exists(const char *rel) {
    struct stat st;
    return lstat(at(rel), &st) == 0;
}

static int text_is(const char *rel, const char *text) {
    char buf[256];
    int fd = open(at(rel), O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n < 0) return 0;
    buf[n] = '\0';
    return strcmp(buf, text) == 0;
}

static mode_t mode_of(const char *rel) {
    struct stat st;
    return lstat(at(rel), &st) == 0 ? (st.st_mode & 07777) : (mode_t)-1;
}

static int link_is(const char *rel, const char *target) {
    char buf[PATH_MAX];
    ssize_t n = readlink(at(rel), buf, sizeof(buf) - 1);
    if (n < 0) return 0;
    buf[n] = '\0';
    return strcmp(buf, target) == 0;
}

/* a/d1/d2/... FS_TREE_MAX_DEPTH + 1 folders deep under rel */
static void deep_chain(const char *rel) {
    char path[1024];
    snprintf(path, sizeof(path), "%s", rel);
    mkd(path);
    for (int i = 0; i <= FS_TREE_MAX_DEPTH; i++) {
        size_t len = strlen(path);
        snprintf(path + len, sizeof(path) - len, "/d");
        mkd(path);
    }
    snprintf(path + strlen(path), sizeof(path) - strlen(path), "/leaf");
    put(path, "deep", 0644);
}

/* The remote copies themes on its RF thread, which has a 128 KB stack (remote_main.c). A copy of
 * the deepest tree that FS_TREE_MAX_DEPTH allows must use much less than that. */
#define COPY_STACK_BYTES (64 * 1024)

/* Returns a pointer that is not NULL when the copy worked */
static void *copy_deepest(void *arg) {
    static int copied;
    (void)arg;
    /* deep/d/d holds FS_TREE_MAX_DEPTH - 1 folders: the deepest tree that is copied */
    return fs_copytree(at("deep/d/d"), at("deepest_copy")) == 0 ? &copied : NULL;
}

/* 1 when the copy of the deepest allowed tree works on a thread with a COPY_STACK_BYTES stack. In
 * a child process: a stack overflow ends only the child. */
static int deepest_copy_fits_stack(void) {
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        pthread_attr_t attr;
        pthread_t t;
        void *ok = NULL;
        pthread_attr_init(&attr);
        if (pthread_attr_setstacksize(&attr, COPY_STACK_BYTES) != 0) _exit(2);
        if (pthread_create(&t, &attr, copy_deepest, NULL) != 0 || pthread_join(t, &ok) != 0) _exit(3);
        _exit(ok ? 0 : 1);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!WIFEXITED(status)) printf("  the copy ended by signal %d\n", WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void test_rmtree(void) {
    printf("[*] fs_rmtree\n");
    /* a tree with files, folders, a link to a folder outside it and a dangling link */
    mkd("outside");
    put("outside/keep", "kept", 0644);
    mkd("t");
    mkd("t/sub");
    mkd("t/sub/sub2");
    mkd("t/empty");
    put("t/file", "x", 0644);
    put("t/sub/.hidden", "x", 0600);
    put("t/sub/sub2/ro", "x", 0444);
    lnk(at("outside"), "t/sub/link_out");
    lnk("missing", "t/dangling");
    errno = 0;
    CHECK(fs_rmtree(at("t")) == 0, "a tree with files, folders and links is removed");
    CHECK(!exists("t"), "the top folder is gone");
    CHECK(text_is("outside/keep", "kept"), "the folder a link points to keeps its files");

    errno = 0;
    CHECK(fs_rmtree(at("never_there")) == 0, "a path that does not exist is not an error");

    put("lone", "x", 0644);
    CHECK(fs_rmtree(at("lone")) == 0 && !exists("lone"), "a single file is removed");

    lnk(at("outside"), "top_link");
    CHECK(fs_rmtree(at("top_link")) == 0 && !exists("top_link"), "a link given as the path is removed");
    CHECK(text_is("outside/keep", "kept"), "the folder it points to is not touched");

    errno = 0;
    CHECK(fs_rmtree("") == -1 && errno == EINVAL, "an empty path is refused");
    errno = 0;
    CHECK(fs_rmtree("/") == -1 && errno == EINVAL, "/ is refused");
    errno = 0;
    CHECK(fs_rmtree("///") == -1 && errno == EINVAL, "/// is refused");

    /* An entry that cannot be removed does not stop the others (not as root: root may remove it) */
    if (geteuid() != 0) {
        mkd("part");
        mkd("part/locked");
        put("part/locked/stuck", "x", 0644);
        put("part/a", "x", 0644);
        put("part/z", "x", 0644);
        chmod(at("part/locked"), 0555);
        errno = 0;
        int rc = fs_rmtree(at("part"));
        CHECK(rc == -1 && errno == EACCES, "a file that cannot be removed: -1 with its errno");
        CHECK(!exists("part/a") && !exists("part/z") && exists("part/locked/stuck"),
              "the other entries are removed all the same");
        chmod(at("part/locked"), 0755);
        CHECK(fs_rmtree(at("part")) == 0 && !exists("part"), "removed once it can be");
    } else {
        printf("  SKIP the permission case (running as root)\n");
    }

    deep_chain("deep");
    errno = 0;
    CHECK(fs_rmtree(at("deep")) == -1 && errno == ELOOP, "a tree deeper than FS_TREE_MAX_DEPTH: ELOOP");
    CHECK(exists("deep"), "and the folders past the limit are kept");
    CHECK(fs_rmtree(at("deep/d/d")) == 0 && fs_rmtree(at("deep")) == 0 && !exists("deep"),
          "removed in two parts");
}

static void test_copytree(void) {
    printf("[*] fs_copytree\n");
    mkd("src");
    mkd("src/theme");
    mkd("src/theme/icons");
    mkd("src/empty");
    put("src/theme/theme.json", "{\"name\":\"dark\"}", 0644);
    put("src/theme/run.sh", "#!/bin/sh\n", 0755);
    put("src/theme/icons/a.png", "PNG", 0600);
    put("src/.hidden", "h", 0644);
    lnk("theme.json", "src/theme/alias.json");
    lnk("/nowhere", "src/dangling");

    mode_t old_umask = umask(022);
    errno = 0;
    CHECK(fs_copytree(at("src"), at("dst")) == 0, "a tree is copied");
    CHECK(text_is("dst/theme/theme.json", "{\"name\":\"dark\"}") && text_is("dst/theme/icons/a.png", "PNG") &&
          text_is("dst/.hidden", "h"), "file data, also in subfolders and hidden files");
    CHECK(mode_of("dst/theme/run.sh") == 0755 && mode_of("dst/theme/theme.json") == 0644 &&
          mode_of("dst/theme/icons/a.png") == 0600, "permission bits of the files");
    struct stat st;
    CHECK(lstat(at("dst/empty"), &st) == 0 && S_ISDIR(st.st_mode), "an empty folder");
    CHECK(link_is("dst/theme/alias.json", "theme.json") && link_is("dst/dangling", "/nowhere"),
          "links are copied as links, not followed");
    CHECK(text_is("src/theme/theme.json", "{\"name\":\"dark\"}"), "the source is unchanged");

    /* the umask applies, as with cp without -p */
    put("src/g.txt", "g", 0666);
    umask(027);
    CHECK(fs_copytree(at("src/g.txt"), at("g_copy")) == 0 && mode_of("g_copy") == 0640,
          "a single file, its mode reduced by the umask");
    umask(022);

    errno = 0;
    CHECK(fs_copytree(at("src"), at("dst")) == -1 && errno == EEXIST, "dst exists: EEXIST");
    errno = 0;
    CHECK(fs_copytree(at("src/theme.json_missing"), at("x")) == -1 && errno == ENOENT, "no source: ENOENT");
    CHECK(!exists("x"), "and nothing is made");

    lnk(at("src/theme"), "src_link");
    CHECK(fs_copytree(at("src_link"), at("link_copy")) == 0 && link_is("link_copy", at("src/theme")),
          "a link given as src is copied as a link (cp -r without -L)");

    /* a read-only source folder: its copy can still be filled */
    mkd("ro");
    put("ro/f", "f", 0644);
    chmod(at("ro"), 0555);
    CHECK(fs_copytree(at("ro"), at("ro_copy")) == 0 && text_is("ro_copy/f", "f"), "a read-only folder is copied");
    chmod(at("ro"), 0755);

    /* an entry of another type stops only itself */
    mkd("odd");
    put("odd/a", "a", 0644);
    mkfifo(at("odd/fifo"), 0644);
    put("odd/z", "z", 0644);
    errno = 0;
    CHECK(fs_copytree(at("odd"), at("odd_copy")) == -1 && errno == ENOTSUP, "a FIFO is not copied: ENOTSUP");
    CHECK(text_is("odd_copy/a", "a") && text_is("odd_copy/z", "z") && !exists("odd_copy/fifo"),
          "the other entries are copied all the same");

    deep_chain("deep");
    errno = 0;
    CHECK(fs_copytree(at("deep"), at("deep_copy")) == -1 && errno == ELOOP,
          "a tree deeper than FS_TREE_MAX_DEPTH: ELOOP");
    CHECK(deepest_copy_fits_stack(), "the deepest tree that is copied fits in a 64 KB thread stack");
    CHECK(fs_rmtree(at("deep/d/d")) == 0 && fs_rmtree(at("deep_copy")) == 0 && fs_rmtree(at("deepest_copy")) == 0,
          "cleanup of the deep trees");
    umask(old_umask);
}

int main(void) {
    const char *base = getenv("TMPDIR");
    if (!base || !base[0]) base = "/tmp";
    snprintf(g_root, sizeof(g_root), "%s/hng_fs_util_XXXXXX", base);
    if (!mkdtemp(g_root)) {
        perror("mkdtemp");
        return 1;
    }
    test_rmtree();
    test_copytree();
    CHECK(fs_rmtree(g_root) == 0, "the test folder is removed");
    if (g_failures) {
        printf("[-] test_fs_util: %d check(s) failed\n", g_failures);
        return 1;
    }
    printf("[+] test_fs_util: all checks passed\n");
    return 0;
}
