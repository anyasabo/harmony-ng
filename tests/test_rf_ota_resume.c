#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <time.h>

#include "remote/remote_state.h"
#include "remote/remote_rf_ota.h"
#include "remote/remote_theme.h"
#include "rf_proto.h"
#include "sha256.h"

/* Mock variables needed by remote_rf_ota.c */
remote_battery_info_t g_battery_info = { 80, 1, 4100, "battery" };
uint8_t g_remote_slot = 1;
bool g_screen_on = true;
volatile bool g_screen_dirty = false;
volatile bool g_is_ota_updating = false;
uint64_t g_ota_start_ms = 0;
volatile uint64_t g_ota_last_packet_ms = 0; /* volatile in remote_state.h */
uint32_t g_ota_total_bytes = 0;
uint32_t g_ota_received_bytes = 0;
uint16_t g_ota_total_chunks = 0;
uint16_t g_ota_received_chunks = 0;
time_t g_last_activity_time = 0;
FILE *g_ota_file = NULL;
int g_rf_fd = -1;
pthread_mutex_t g_rf_write_mutex = PTHREAD_MUTEX_INITIALIZER; /* RF frame writes (remote_state.c) */
uint8_t g_rf_pm = RF_PM_ACTIVE;   /* CC2544 power mode, set during an OTA transfer */
/* Power source; only read after a finished install, which this test never reaches (no OTA_END) */
bool is_remote_docked(void) { return true; }
bool remote_on_external_power(void) { return true; }
pthread_mutex_t g_ota_lock = PTHREAD_MUTEX_INITIALIZER; /* remote_state.c */
theme_t g_theme; /* the OTA overlay draws in the theme's colours */

/* Stubs for icon rx and activities referenced by handle_icon_frame in remote_rf_ota */
FILE *g_icon_rx_file = NULL;
uint32_t g_icon_rx_bytes = 0;
uint32_t g_icon_rx_tot_bytes = 0;
uint16_t g_icon_rx_chunks = 0;
uint8_t g_icon_rx_type = 0;
char g_icon_rx_id[32] = {0};
activity_item_t g_activities[MAX_ACTIVITIES];
rf_activity_t g_rf_activities[MAX_ACTIVITIES];
int g_activity_count = 0;
int g_rf_activity_count = 0;
void fb_invalidate_png_cache(void) {}

/* The test moves this clock forward: the remote saves its resume checkpoint at most every 500 ms
 * (remote_rf_ota.c), and the test sends its chunks within a millisecond */
static uint64_t s_clock_skew_ms = 0;
uint64_t get_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L) + s_clock_skew_ms;
}

/* Stubs for UI & power functions called by remote_rf_ota */
void fb_set_blank(bool blank) { (void)blank; }
void fb_fill_rect(int x, int y, int w, int h, uint16_t color) { (void)x; (void)y; (void)w; (void)h; (void)color; }
void fb_draw_rect(int x, int y, int w, int h, uint16_t color) { (void)x; (void)y; (void)w; (void)h; (void)color; }
void fb_draw_text_aa(int x, int y, const char *text, uint16_t color, const void *font) { (void)x; (void)y; (void)text; (void)color; (void)font; }
const char *tr(remote_str_id_t id) { (void)id; return "text"; }
void read_remote_battery(void) {}
void render_screen(void) {}

/* Mock RF transmit capturing */
static rf_frame_t s_last_sent_ack;
int rf_send_frame(rf_frame_t *f) {
    if (f) memcpy(&s_last_sent_ack, f, sizeof(s_last_sent_ack));
    return 0;
}

/* link() fails while s_fail_link is set (built with -Wl,--wrap=link): a file system without hard
 * links, where ota_replace_file() copies the backup instead */
static int s_fail_link;
int __real_link(const char *oldpath, const char *newpath);
int __wrap_link(const char *oldpath, const char *newpath) {
    if (s_fail_link) {
        errno = EPERM;
        return -1;
    }
    return __real_link(oldpath, newpath);
}

/* unlinkat() fails while s_fail_unlinkat is set (-Wl,--wrap=unlinkat): fs_rmtree() cannot empty
 * a folder */
static int s_fail_unlinkat;
int __real_unlinkat(int dirfd, const char *path, int flags);
int __wrap_unlinkat(int dirfd, const char *path, int flags) {
    if (s_fail_unlinkat) {
        errno = EACCES;
        return -1;
    }
    return __real_unlinkat(dirfd, path, flags);
}

/* execv() of /bin/busybox runs s_bin_busybox instead, when set (-Wl,--wrap=execv): the test cannot
 * write /bin. Called in the child after fork(): no allocation. */
static const char *s_bin_busybox;
int __real_execv(const char *path, char *const argv[]);
int __wrap_execv(const char *path, char *const argv[]) {
    if (s_bin_busybox && strcmp(path, "/bin/busybox") == 0) path = s_bin_busybox;
    return __real_execv(path, argv);
}

static void put_file(const char *path, const void *data, size_t len, mode_t mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    assert(fd >= 0);
    assert(write(fd, data, len) == (ssize_t)len);
    assert(close(fd) == 0);
}

static void put_text(const char *path, const char *text) {
    put_file(path, text, strlen(text), 0644);
}

/* 1 when path holds exactly len bytes of data */
static int file_is(const char *path, const void *data, size_t len) {
    static uint8_t buf[8192];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    return n == len && memcmp(buf, data, len) == 0;
}

static int text_is(const char *path, const char *text) {
    return file_is(path, text, strlen(text));
}

static int is_dir(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int gone(const char *path) {
    struct stat st;
    return lstat(path, &st) != 0 && errno == ENOENT;
}

/* Runs a fixture command of the test (tar, gzip) */
static void sh(const char *fmt, ...) {
    char cmd[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);
    if (system(cmd) != 0) {
        printf("[-] fixture command failed: %s\n", cmd);
        exit(1);
    }
}

/* An ELF header and some bytes: what the installer takes for a binary */
static const uint8_t k_fake_elf[] = { 0x7F, 'E', 'L', 'F', 1, 1, 1, 0, 'r', 'e', 'm', 'o', 't', 'e', '_', 'u', 'i' };

/* Sends a whole image as stop-and-wait chunks, then OTA_END with its SHA-256 digest (or a wrong
 * one) and returns the status of the OTA_END ACK */
static uint8_t send_image(const uint8_t *data, size_t len, bool good_digest) {
    uint16_t chunks = (uint16_t)((len + RF_OTA_CHUNK_BYTES - 1) / RF_OTA_CHUNK_BYTES);
    uint32_t crc = rf_crc32(data, len);
    rf_frame_t f;
    memset(&f, 0, sizeof(f));
    f.msg_type = RF_MSG_OTA_START;
    f.seq = 1;
    for (int i = 0; i < 4; i++) f.payload[i] = (uint8_t)(len >> (8 * i));
    f.payload[4] = (uint8_t)(chunks & 0xFF);
    f.payload[5] = (uint8_t)(chunks >> 8);
    for (int i = 0; i < 4; i++) f.payload[6 + i] = (uint8_t)(crc >> (8 * i));
    assert(handle_ota_frame(&f) && g_is_ota_updating);
    for (uint16_t c = 0; c < chunks; c++) {
        size_t off = (size_t)c * RF_OTA_CHUNK_BYTES;
        size_t n = len - off < RF_OTA_CHUNK_BYTES ? len - off : RF_OTA_CHUNK_BYTES;
        memset(&f, 0, sizeof(f));
        f.msg_type = RF_MSG_OTA_CHUNK;
        f.flags = RF_FLAG_ACK_REQ;
        f.seq = (uint8_t)(c & 0x0F);
        f.payload[0] = (uint8_t)(c & 0xFF);
        f.payload[1] = (uint8_t)(c >> 8);
        f.payload[2] = (uint8_t)n;
        memcpy(&f.payload[3], data + off, n);
        assert(handle_ota_frame(&f));
    }
    uint8_t digest[32];
    sha256_hash(data, len, digest);
    if (!good_digest) digest[0] ^= 0xFF;
    memset(&f, 0, sizeof(f));
    f.msg_type = RF_MSG_OTA_END;
    f.seq = 2;
    f.payload[0] = 0x01; /* SHA-256 digest follows (its first 20 bytes) */
    memcpy(&f.payload[1], digest, 20);
    assert(handle_ota_frame(&f));
    assert(s_last_sent_ack.msg_type == RF_MSG_ACK);
    return s_last_sent_ack.payload[1];
}

/* Step 10: the backup of a replaced file is a copy when link() fails */
static void test_backup_without_link(void) {
    char dir[] = "/tmp/remote_ota_nolink_XXXXXX";
    assert(mkdtemp(dir) != NULL);
    char cur[128], neu[128], bak[128];
    snprintf(cur, sizeof(cur), "%s/init.sh", dir);
    snprintf(neu, sizeof(neu), "%s/init.sh.new", dir);
    snprintf(bak, sizeof(bak), "%s/init.sh.bak", dir);
    put_text(cur, "old init");
    put_text(bak, "older init");
    put_text(neu, "new init");
    s_fail_link = 1;
    assert(ota_replace_file(neu, cur, bak) == 0);
    s_fail_link = 0;
    assert(text_is(cur, "new init"));
    assert(text_is(bak, "old init"));
    assert(gone(neu));
    unlink(cur); unlink(bak); rmdir(dir);
    printf("[+] Step 10 passed: without hard links the backup is a copy of the replaced file\n");
}

/* Step 11: a tar.gz package, a gzip binary and a plain binary are told apart and unpacked */
static void test_unpack_image(void) {
    char root[] = "/tmp/remote_ota_unpack_XXXXXX";
    assert(mkdtemp(root) != NULL);
    char src[160], pkg[160], img[160], bin_new[160], path[256], bin_path[128];
    snprintf(src, sizeof(src), "%s/src", root);
    snprintf(pkg, sizeof(pkg), "%s/pkg", root);
    snprintf(img, sizeof(img), "%s/image.gz", root);
    snprintf(bin_new, sizeof(bin_new), "%s/remote_ui.new", root);
    struct stat st;

    /* a package with remote_ui at its top: unpacked into an emptied pkg */
    sh("mkdir -p '%s/themes/dark' '%s'", src, pkg);
    snprintf(path, sizeof(path), "%s/remote_ui", src); put_file(path, k_fake_elf, sizeof(k_fake_elf), 0755);
    snprintf(path, sizeof(path), "%s/init.sh", src); put_text(path, "#!/bin/sh\n");
    snprintf(path, sizeof(path), "%s/themes/dark/theme.json", src); put_text(path, "{}");
    snprintf(path, sizeof(path), "%s/stale", pkg); put_text(path, "from an earlier update");
    sh("tar -czf '%s' -C '%s' .", img, src);
    assert(ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path)) == 1);
    snprintf(path, sizeof(path), "%s/remote_ui", pkg);
    assert(strcmp(bin_path, path) == 0);
    assert(file_is(bin_path, k_fake_elf, sizeof(k_fake_elf)));
    snprintf(path, sizeof(path), "%s/themes/dark/theme.json", pkg); assert(text_is(path, "{}"));
    snprintf(path, sizeof(path), "%s/stale", pkg); assert(gone(path));
    assert(gone(bin_new));

    /* a package with bin/remote_ui */
    sh("rm -rf '%s' && mkdir -p '%s/bin'", src, src);
    snprintf(path, sizeof(path), "%s/bin/remote_ui", src); put_file(path, k_fake_elf, sizeof(k_fake_elf), 0755);
    sh("tar -czf '%s' -C '%s' .", img, src);
    assert(ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path)) == 1);
    snprintf(path, sizeof(path), "%s/bin/remote_ui", pkg);
    assert(strcmp(bin_path, path) == 0);
    snprintf(path, sizeof(path), "%s/remote_ui", pkg); assert(gone(path));

    /* a tar.gz without remote_ui is no package: the decompressed tar goes to bin_new (and fails the
     * caller's ELF check) */
    sh("rm -rf '%s' && mkdir -p '%s'", src, src);
    snprintf(path, sizeof(path), "%s/init.sh", src); put_text(path, "#!/bin/sh\n");
    sh("tar -czf '%s' -C '%s' .", img, src);
    assert(ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path)) == 0);
    assert(strcmp(bin_path, bin_new) == 0);
    assert(stat(bin_new, &st) == 0 && st.st_size > 0);

    /* a gzip binary: decompressed to bin_new, executable */
    snprintf(path, sizeof(path), "%s/plain_elf", root);
    put_file(path, k_fake_elf, sizeof(k_fake_elf), 0644);
    sh("gzip -c '%s' > '%s'", path, img);
    unlink(bin_new);
    assert(ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path)) == 0);
    assert(strcmp(bin_path, bin_new) == 0);
    assert(file_is(bin_new, k_fake_elf, sizeof(k_fake_elf)));
    assert(stat(bin_new, &st) == 0 && (st.st_mode & 0111) == 0111);

    /* a binary that is not compressed: copied to bin_new as it is, executable */
    put_file(img, k_fake_elf, sizeof(k_fake_elf), 0644);
    unlink(bin_new);
    assert(ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path)) == 0);
    assert(file_is(bin_new, k_fake_elf, sizeof(k_fake_elf)));
    assert(stat(bin_new, &st) == 0 && (st.st_mode & 0111) == 0111);

    /* that copy cut part-way (no space left): no bin_new. A cut copy kept the ELF header, and the
     * install took it for a whole binary. */
    {
        static uint8_t big_elf[4096];
        memset(big_elf, 0x5A, sizeof(big_elf));
        memcpy(big_elf, k_fake_elf, sizeof(k_fake_elf));
        put_file(img, big_elf, sizeof(big_elf), 0644);
        unlink(bin_new);
        struct rlimit old_lim, lim;
        getrlimit(RLIMIT_FSIZE, &old_lim);
        lim = old_lim;
        lim.rlim_cur = 1024;
        signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &lim);
        int rc = ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path));
        setrlimit(RLIMIT_FSIZE, &old_lim);
        assert(rc == 0);
        assert(gone(bin_new));
    }

    sh("rm -rf '%s'", root);
    printf("[+] Step 11 passed: package, gzip binary and plain binary unpacked as before\n");
}

/* Step 12: the themes of a package replace the installed ones of the same name, other themes stay */
static void test_install_themes(void) {
    char root[] = "/tmp/remote_ota_themes_XXXXXX";
    assert(mkdtemp(root) != NULL);
    char pkg[160], themes[160], other[160], path[256];
    snprintf(pkg, sizeof(pkg), "%s/pkg_themes", root);
    snprintf(themes, sizeof(themes), "%s/themes", root);
    snprintf(other, sizeof(other), "%s/elsewhere", root);
    sh("mkdir -p '%s/dark/icons' '%s/light' '%s/dark/old_icons' '%s/custom' '%s'", pkg, pkg, themes, themes, other);
    snprintf(path, sizeof(path), "%s/dark/theme.json", pkg); put_text(path, "new dark");
    snprintf(path, sizeof(path), "%s/dark/icons/a.png", pkg); put_text(path, "new icon");
    snprintf(path, sizeof(path), "%s/light/theme.json", pkg); put_text(path, "new light");
    snprintf(path, sizeof(path), "%s/README", pkg); put_text(path, "not a theme");
    snprintf(path, sizeof(path), "%s/dark/theme.json", themes); put_text(path, "old dark");
    snprintf(path, sizeof(path), "%s/dark/old_icons/b.png", themes); put_text(path, "old icon");
    snprintf(path, sizeof(path), "%s/custom/theme.json", themes); put_text(path, "user theme");
    /* stray files of older builds at the top of the themes folder, a hidden file, a link */
    snprintf(path, sizeof(path), "%s/theme.json", themes); put_text(path, "stray");
    snprintf(path, sizeof(path), "%s/.hidden", themes); put_text(path, "hidden");
    snprintf(path, sizeof(path), "%s/keep", other); put_text(path, "kept");
    snprintf(path, sizeof(path), "%s/linked", themes); assert(symlink(other, path) == 0);

    ota_install_themes(pkg, themes);
    snprintf(path, sizeof(path), "%s/dark/theme.json", themes); assert(text_is(path, "new dark"));
    snprintf(path, sizeof(path), "%s/dark/icons/a.png", themes); assert(text_is(path, "new icon"));
    snprintf(path, sizeof(path), "%s/dark/old_icons", themes); assert(gone(path)); /* replaced, not merged */
    snprintf(path, sizeof(path), "%s/light/theme.json", themes); assert(text_is(path, "new light"));
    snprintf(path, sizeof(path), "%s/custom/theme.json", themes); assert(text_is(path, "user theme"));
    snprintf(path, sizeof(path), "%s/README", themes); assert(gone(path));
    snprintf(path, sizeof(path), "%s/theme.json", themes); assert(gone(path));
    snprintf(path, sizeof(path), "%s/.hidden", themes); assert(text_is(path, "hidden")); /* not in the * glob */
    snprintf(path, sizeof(path), "%s/linked", themes); assert(gone(path)); /* the link, not its folder */
    snprintf(path, sizeof(path), "%s/keep", other); assert(text_is(path, "kept"));
    snprintf(path, sizeof(path), "%s/dark/theme.json", pkg); assert(text_is(path, "new dark"));

    /* no themes folder yet: it is made */
    sh("rm -rf '%s'", themes);
    ota_install_themes(pkg, themes);
    assert(is_dir(themes));
    snprintf(path, sizeof(path), "%s/light/theme.json", themes); assert(text_is(path, "new light"));

    /* a package without themes: only the stray top-level files go */
    snprintf(path, sizeof(path), "%s/theme.json", themes); put_text(path, "stray");
    snprintf(path, sizeof(path), "%s/no_such_dir", root);
    ota_install_themes(path, themes);
    snprintf(path, sizeof(path), "%s/theme.json", themes); assert(gone(path));
    snprintf(path, sizeof(path), "%s/dark/theme.json", themes); assert(text_is(path, "new dark"));

    sh("rm -rf '%s'", root);
    printf("[+] Step 12 passed: package themes replace the installed ones of the same name, others stay\n");
}

/* Step 13: an image that fails its checks leaves no files of the update behind */
static void test_failed_image_cleanup(void) {
    static const char *const k_left[] = { "/tmp/remote_ui.ota.gz", "/tmp/remote_ui.ota.meta", "/tmp/remote_ota_pkg",
                                          "/data/remote_ui.new" /* in the mock folder */, NULL };
    uint8_t img[300];
    for (size_t i = 0; i < sizeof(img); i++) img[i] = (uint8_t)(i * 7 + 3);

    /* wrong digest: status 0x06, the image, its checkpoint and an old package folder removed */
    sh("mkdir -p /tmp/remote_ota_pkg && touch /tmp/remote_ota_pkg/stale");
    assert(send_image(img, sizeof(img), false) == 0x06);
    assert(!g_is_ota_updating);
    for (int i = 0; k_left[i]; i++) assert(gone(k_left[i]));

    /* right digest but no binary in it: status 0x05, the same files removed (also the copy of the
     * image in /data/remote_ui.new) */
    assert(send_image(img, sizeof(img), true) == 0x05);
    assert(!g_is_ota_updating);
    for (int i = 0; k_left[i]; i++) assert(gone(k_left[i]));
    printf("[+] Step 13 passed: an image that fails its checks is removed with its checkpoint and package folder\n");
}

/* Step 14: a tar that hangs is stopped after OTA_RUN_MAX_MS, and the BusyBox in /data unpacks the
 * package (the order of the shell command before) */
static void test_unpack_fallback(void) {
    char root[] = "/tmp/remote_ota_fallback_XXXXXX";
    assert(mkdtemp(root) != NULL);
    char src[160], pkg[160], img[160], bin_new[160], bin_dir[160], path[256], bin_path[128], real_tar[256] = "";
    snprintf(src, sizeof(src), "%s/src", root);
    snprintf(pkg, sizeof(pkg), "%s/pkg", root);
    snprintf(img, sizeof(img), "%s/image.gz", root);
    snprintf(bin_new, sizeof(bin_new), "%s/remote_ui.new", root);
    snprintf(bin_dir, sizeof(bin_dir), "%s/bin", root);
    sh("mkdir -p '%s' '%s'", src, bin_dir);
    snprintf(path, sizeof(path), "%s/remote_ui", src); put_file(path, k_fake_elf, sizeof(k_fake_elf), 0755);
    sh("tar -czf '%s' -C '%s' .", img, src);

    /* the host's tar, for the stand-in of /data/busybox */
    const char *old_path = getenv("PATH");
    assert(old_path);
    char *saved_path = strdup(old_path);
    for (char *dir = strtok(saved_path, ":"); dir && !real_tar[0]; dir = strtok(NULL, ":")) {
        snprintf(path, sizeof(path), "%s/tar", dir);
        if (access(path, X_OK) == 0) snprintf(real_tar, sizeof(real_tar), "%s", path);
    }
    free(saved_path);
    assert(real_tar[0]);
    saved_path = strdup(old_path);

    /* PATH has only a tar that hangs; /data/busybox (the mock folder) runs the real tar. Both
     * scripts put the PATH of the test back for sleep and for the gzip of tar. */
    char script[4096];
    snprintf(path, sizeof(path), "%s/tar", bin_dir);
    snprintf(script, sizeof(script), "#!/bin/sh\nPATH='%s'\nexec sleep 30\n", saved_path);
    put_file(path, script, strlen(script), 0755);
    char stand_in[4096];
    snprintf(stand_in, sizeof(stand_in), "#!/bin/sh\nPATH='%s'\n[ \"$1\" = tar ] || exit 99\nshift\nexec '%s' \"$@\"\n",
             saved_path, real_tar);
    put_file("/data/busybox", stand_in, strlen(stand_in), 0755);
    setenv("PATH", bin_dir, 1);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int rc = ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path));
    clock_gettime(CLOCK_MONOTONIC, &t1);
    setenv("PATH", saved_path, 1);
    free(saved_path);
    long ms = (t1.tv_sec - t0.tv_sec) * 1000L + (t1.tv_nsec - t0.tv_nsec) / 1000000L;
    printf("[*] the hanging tar was stopped, unpacked after %ld ms\n", ms);
    assert(rc == 1);
    snprintf(path, sizeof(path), "%s/remote_ui", pkg);
    assert(strcmp(bin_path, path) == 0 && file_is(path, k_fake_elf, sizeof(k_fake_elf)));
    assert(ms >= OTA_RUN_MAX_MS && ms < OTA_RUN_MAX_MS + 10000);

    unlink("/data/busybox");
    sh("rm -rf '%s'", root);
    printf("[+] Step 14 passed: a hanging tar is stopped and the next one of the list unpacks the package\n");
}

/* The host's tar, for the stand-ins of BusyBox */
static void find_tar(char *out, size_t size) {
    char path[256];
    char *dirs = strdup(getenv("PATH"));
    out[0] = '\0';
    for (char *dir = strtok(dirs, ":"); dir && !out[0]; dir = strtok(NULL, ":")) {
        snprintf(path, sizeof(path), "%s/tar", dir);
        if (access(path, X_OK) == 0) snprintf(out, size, "%s", path);
    }
    free(dirs);
    assert(out[0]);
}

/* Step 15: no tar in PATH and no /data/busybox: the BusyBox of the root file system unpacks */
static void test_unpack_bin_busybox(void) {
    char root[] = "/tmp/remote_ota_binbb_XXXXXX";
    assert(mkdtemp(root) != NULL);
    char src[160], pkg[160], img[160], bin_new[160], bin_dir[160], stand_in_path[160], path[256], bin_path[128];
    char real_tar[256];
    snprintf(src, sizeof(src), "%s/src", root);
    snprintf(pkg, sizeof(pkg), "%s/pkg", root);
    snprintf(img, sizeof(img), "%s/image.gz", root);
    snprintf(bin_new, sizeof(bin_new), "%s/remote_ui.new", root);
    snprintf(bin_dir, sizeof(bin_dir), "%s/bin", root);
    snprintf(stand_in_path, sizeof(stand_in_path), "%s/busybox", root);
    sh("mkdir -p '%s' '%s'", src, bin_dir);
    snprintf(path, sizeof(path), "%s/remote_ui", src); put_file(path, k_fake_elf, sizeof(k_fake_elf), 0755);
    sh("tar -czf '%s' -C '%s' .", img, src);
    find_tar(real_tar, sizeof(real_tar));

    char *saved_path = strdup(getenv("PATH"));
    char stand_in[4096];
    snprintf(stand_in, sizeof(stand_in), "#!/bin/sh\nPATH='%s'\n[ \"$1\" = tar ] || exit 99\nshift\nexec '%s' \"$@\"\n",
             saved_path, real_tar);
    put_file(stand_in_path, stand_in, strlen(stand_in), 0755);
    unlink("/data/busybox");
    setenv("PATH", bin_dir, 1); /* an empty folder: no tar */
    s_bin_busybox = stand_in_path;
    int rc = ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path));
    s_bin_busybox = NULL;
    setenv("PATH", saved_path, 1);
    free(saved_path);
    assert(rc == 1);
    snprintf(path, sizeof(path), "%s/remote_ui", pkg);
    assert(strcmp(bin_path, path) == 0 && file_is(path, k_fake_elf, sizeof(k_fake_elf)));

    sh("rm -rf '%s'", root);
    printf("[+] Step 15 passed: without tar in PATH or /data/busybox, /bin/busybox unpacks the package\n");
}

/* Step 16: a package folder that cannot be emptied stops the unpack. Its old files (an init.sh of
 * an earlier package) must not be installed with the new binary. */
static void test_unpack_dirty_pkg_dir(void) {
    char root[] = "/tmp/remote_ota_dirty_XXXXXX";
    assert(mkdtemp(root) != NULL);
    char src[160], pkg[160], img[160], bin_new[160], path[256], bin_path[128];
    snprintf(src, sizeof(src), "%s/src", root);
    snprintf(pkg, sizeof(pkg), "%s/pkg", root);
    snprintf(img, sizeof(img), "%s/image.gz", root);
    snprintf(bin_new, sizeof(bin_new), "%s/remote_ui.new", root);
    sh("mkdir -p '%s' '%s'", src, pkg);
    snprintf(path, sizeof(path), "%s/remote_ui", src); put_file(path, k_fake_elf, sizeof(k_fake_elf), 0755);
    sh("tar -czf '%s' -C '%s' .", img, src);
    snprintf(path, sizeof(path), "%s/init.sh", pkg); put_text(path, "#!/bin/sh\n# of an earlier package\n");

    s_fail_unlinkat = 1;
    int rc = ota_unpack_image(img, pkg, bin_new, bin_path, sizeof(bin_path));
    s_fail_unlinkat = 0;
    assert(rc == -1);
    assert(bin_path[0] == '\0');
    assert(gone(bin_new));
    snprintf(path, sizeof(path), "%s/remote_ui", pkg); assert(gone(path)); /* not unpacked */

    sh("rm -rf '%s'", root);
    printf("[+] Step 16 passed: a package folder that cannot be emptied stops the unpack\n");
}

int main(void) {
    printf("[*] Starting test_rf_ota_resume unit test...\n");

    /* Clean old test artifacts */
    unlink("/tmp/remote_ui.ota.gz");
    unlink("/tmp/remote_ui.ota.meta");

    /* 1. Generate synthetic payload of 2,200 bytes = 100 chunks of 22 bytes */
    const size_t test_size = 2200;
    const uint16_t total_chunks = (uint16_t)((test_size + 21) / 22);
    uint8_t synthetic_data[2200];
    for (size_t i = 0; i < test_size; i++) {
        synthetic_data[i] = (uint8_t)((i * 37 + 13) & 0xFF);
    }

    uint32_t file_crc = rf_crc32(synthetic_data, test_size);
    uint8_t expected_digest[32] = {0};
    sha256_hash(synthetic_data, test_size, expected_digest);

    /* 2. Step 1: RF_MSG_OTA_START (Clean Start) */
    rf_frame_t start_f;
    memset(&start_f, 0, sizeof(start_f));
    start_f.msg_type = RF_MSG_OTA_START;
    start_f.seq = 1;
    start_f.payload[0] = (uint8_t)(test_size & 0xFF);
    start_f.payload[1] = (uint8_t)((test_size >> 8) & 0xFF);
    start_f.payload[2] = 0;
    start_f.payload[3] = 0;
    start_f.payload[4] = (uint8_t)(total_chunks & 0xFF);
    start_f.payload[5] = (uint8_t)((total_chunks >> 8) & 0xFF);
    start_f.payload[6] = (uint8_t)(file_crc & 0xFF);
    start_f.payload[7] = (uint8_t)((file_crc >> 8) & 0xFF);
    start_f.payload[8] = (uint8_t)((file_crc >> 16) & 0xFF);
    start_f.payload[9] = (uint8_t)((file_crc >> 24) & 0xFF);

    bool res = handle_ota_frame(&start_f);
    assert(res == true);
    assert(g_is_ota_updating == true);
    assert(g_ota_received_chunks == 0);
    /* ACK payload[2..3] must report resume_chunk = 0 */
    uint16_t res_chunk = (uint16_t)s_last_sent_ack.payload[2] | ((uint16_t)s_last_sent_ack.payload[3] << 8);
    assert(res_chunk == 0);
    printf("[+] Step 1 passed: OTA_START clean start initialized (resume_chunk=0)\n");

    /* 3. Step 2: Stream chunks 0 .. 49. Only the first chunk's checkpoint is written at once; 600 ms
     *    later the last one writes the next (contiguous count 50) */
    for (uint16_t c = 0; c < 50; c++) {
        if (c == 49) s_clock_skew_ms += 600;
        rf_frame_t chunk_f;
        memset(&chunk_f, 0, sizeof(chunk_f));
        chunk_f.msg_type = RF_MSG_OTA_CHUNK;
        chunk_f.flags = (c % 4 == 0 || c == 49) ? RF_FLAG_ACK_REQ : 0;
        chunk_f.seq = (uint8_t)(c & 0x0F);
        chunk_f.payload[0] = (uint8_t)(c & 0xFF);
        chunk_f.payload[1] = (uint8_t)((c >> 8) & 0xFF);
        chunk_f.payload[2] = 22;
        memcpy(&chunk_f.payload[3], synthetic_data + (c * 22), 22);

        assert(handle_ota_frame(&chunk_f) == true);
    }
    assert(g_ota_received_chunks == 50);
    printf("[+] Step 2 passed: Received 50 chunks (g_ota_received_chunks=50)\n");

    /* 4. Step 3: Retransmit duplicate chunks 20 .. 25 (idempotency check) */
    for (uint16_t c = 20; c <= 25; c++) {
        rf_frame_t dup_f;
        memset(&dup_f, 0, sizeof(dup_f));
        dup_f.msg_type = RF_MSG_OTA_CHUNK;
        dup_f.flags = RF_FLAG_ACK_REQ;
        dup_f.seq = (uint8_t)(c & 0x0F);
        dup_f.payload[0] = (uint8_t)(c & 0xFF);
        dup_f.payload[1] = (uint8_t)((c >> 8) & 0xFF);
        dup_f.payload[2] = 22;
        memcpy(&dup_f.payload[3], synthetic_data + (c * 22), 22);

        assert(handle_ota_frame(&dup_f) == true);
    }
    /* Count must STILL be 50 without duplicate increments */
    assert(g_ota_received_chunks == 50);
    assert(g_ota_received_bytes == 50 * 22);
    printf("[+] Step 3 passed: Duplicate chunk retransmission handled idempotently (no count inflation)\n");

    /* 5. Step 4: Simulate RF link disruption & restart with Resume */
    if (g_ota_file) {
        fflush(g_ota_file);
        fclose(g_ota_file);
        g_ota_file = NULL;
    }
    g_is_ota_updating = false;

    /* New OTA_START with same CRC32 */
    res = handle_ota_frame(&start_f);
    assert(res == true);
    assert(g_is_ota_updating == true);
    res_chunk = (uint16_t)s_last_sent_ack.payload[2] | ((uint16_t)s_last_sent_ack.payload[3] << 8);
    printf("[*] Remote returned resume_chunk=%u in ACK\n", res_chunk);
    assert(res_chunk == 50);
    assert(g_ota_received_chunks == 50);
    assert(g_ota_received_bytes == 50 * 22);
    printf("[+] Step 4 passed: Resume detected checkpoint at chunk 50!\n");

    /* 6. Step 5: Send remaining chunks 50 .. 99 */
    for (uint16_t c = 50; c < 100; c++) {
        rf_frame_t chunk_f;
        memset(&chunk_f, 0, sizeof(chunk_f));
        chunk_f.msg_type = RF_MSG_OTA_CHUNK;
        chunk_f.flags = ((c + 1 == 100) || (c % 4 == 0)) ? RF_FLAG_ACK_REQ : 0;
        chunk_f.seq = (uint8_t)(c & 0x0F);
        chunk_f.payload[0] = (uint8_t)(c & 0xFF);
        chunk_f.payload[1] = (uint8_t)((c >> 8) & 0xFF);
        chunk_f.payload[2] = 22;
        memcpy(&chunk_f.payload[3], synthetic_data + (c * 22), 22);

        assert(handle_ota_frame(&chunk_f) == true);
    }
    assert(g_ota_received_chunks == 100);
    printf("[+] Step 5 passed: Streamed chunks 50..99 to completion (total=100)\n");

    /* 7. Step 6: Verify file on disk matches byte-for-byte */
    if (g_ota_file) {
        fflush(g_ota_file);
        fclose(g_ota_file);
        g_ota_file = NULL;
    }
    FILE *fcheck = fopen("/tmp/remote_ui.ota.gz", "rb");
    assert(fcheck != NULL);
    uint8_t written_data[2200];
    size_t rd = fread(written_data, 1, sizeof(written_data), fcheck);
    fclose(fcheck);
    assert(rd == test_size);
    assert(memcmp(written_data, synthetic_data, test_size) == 0);
    printf("[+] Step 6 passed: Written file matches synthetic test payload 100%% byte-for-byte!\n");

    /* 8. Step 7: installing the binary keeps the old one unless the new one is complete */
    {
        char dir[] = "/tmp/remote_ota_install_XXXXXX";
        assert(mkdtemp(dir) != NULL);
        char cur[128], neu[128], bak[128], src[128];
        snprintf(cur, sizeof(cur), "%s/remote_ui", dir);
        snprintf(neu, sizeof(neu), "%s/remote_ui.new", dir);
        snprintf(bak, sizeof(bak), "%s/remote_ui.bak", dir);
        snprintf(src, sizeof(src), "%s/package_remote_ui", dir);
        FILE *fo = fopen(cur, "wb");
        assert(fo); fputs("old binary", fo); fclose(fo);
        FILE *fs = fopen(src, "wb");
        assert(fs); fwrite(synthetic_data, 1, test_size, fs); fclose(fs);
        uint8_t back[2200];
        struct stat st;

        /* not enough free space: refused before anything is written */
        assert(ota_stage_file(src, neu, (uint64_t)1 << 62) != 0);
        assert(access(neu, F_OK) != 0);

        /* the copy stops part-way (no space left): refused, nothing left behind */
        struct rlimit old_lim, lim;
        getrlimit(RLIMIT_FSIZE, &old_lim);
        lim = old_lim;
        lim.rlim_cur = 1024;
        signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &lim);
        int cut_rc = ota_stage_file(src, neu, 0);
        setrlimit(RLIMIT_FSIZE, &old_lim);
        assert(cut_rc != 0);
        assert(access(neu, F_OK) != 0);

        /* nothing to switch to: the current binary stays */
        assert(ota_replace_file(neu, cur, bak) != 0);
        FILE *fc = fopen(cur, "rb");
        assert(fc); size_t n = fread(back, 1, sizeof(back), fc); fclose(fc);
        assert(n == strlen("old binary") && memcmp(back, "old binary", n) == 0);

        /* a complete copy is switched in with one rename, the old binary kept as the backup */
        assert(ota_stage_file(src, neu, 0) == 0);
        assert(stat(neu, &st) == 0 && st.st_size == (off_t)test_size && (st.st_mode & 0111));
        assert(ota_replace_file(neu, cur, bak) == 0);
        fc = fopen(cur, "rb");
        assert(fc); n = fread(back, 1, sizeof(back), fc); fclose(fc);
        assert(n == test_size && memcmp(back, synthetic_data, test_size) == 0);
        fc = fopen(bak, "rb");
        assert(fc); n = fread(back, 1, sizeof(back), fc); fclose(fc);
        assert(n == strlen("old binary") && memcmp(back, "old binary", n) == 0);
        assert(access(neu, F_OK) != 0);

        unlink(cur); unlink(bak); unlink(src); rmdir(dir);
        printf("[+] Step 7 passed: binary install is refused without space or on a cut copy, and switched by rename\n");
    }

    /* 9. Step 8: the boot hook and the scripts of a package are installed all or none, by rename */
    {
        char root[] = "/tmp/remote_ota_files_XXXXXX";
        assert(mkdtemp(root) != NULL);
        char pkg[128], data[128], initd[128], path[256];
        snprintf(pkg, sizeof(pkg), "%s/pkg", root);
        snprintf(data, sizeof(data), "%s/data", root);
        snprintf(initd, sizeof(initd), "%s/initd", root);
        assert(mkdir(pkg, 0755) == 0 && mkdir(data, 0755) == 0 && mkdir(initd, 0755) == 0);
        char big[2048];
        memset(big, '#', sizeof(big));
        struct { const char *dir, *name, *text; } seed[] = {
            { pkg, "rcS.local", "new boot hook" }, { pkg, "init.sh", NULL }, { pkg, "remote_sync", "new sync" },
            { pkg, "remote_ui", "not a script" }, { pkg, "notes.txt", "not installed" },
            { data, "init.sh", "old init" }, { data, "rcS.local", "old data hook" }, { initd, "rcS.local", "old boot hook" },
        };
        for (size_t i = 0; i < sizeof(seed) / sizeof(seed[0]); i++) {
            snprintf(path, sizeof(path), "%s/%s", seed[i].dir, seed[i].name);
            FILE *fw = fopen(path, "wb");
            assert(fw);
            if (seed[i].text) fputs(seed[i].text, fw);
            else fwrite(big, 1, sizeof(big), fw); /* the new init.sh: larger than the cut below */
            fclose(fw);
        }
#define READ_BACK(dir, name, buf) do { snprintf(path, sizeof(path), "%s/%s", dir, name); \
            FILE *fr_ = fopen(path, "rb"); assert(fr_); size_t n_ = fread(buf, 1, sizeof(buf) - 1, fr_); \
            buf[n_] = 0; fclose(fr_); } while (0)
#define GONE(dir, name) (snprintf(path, sizeof(path), "%s/%s", dir, name), access(path, F_OK) != 0)
        char got[4096];

        ota_file_t files[OTA_MAX_PKG_FILES];
        int n = ota_package_files(pkg, data, initd, files, OTA_MAX_PKG_FILES);
        assert(n == 4); /* rcS.local twice, init.sh, remote_sync */

        /* not enough space: nothing staged, every installed file unchanged */
        assert(ota_stage_files(files, n, (uint64_t)1 << 62) != 0);
        assert(GONE(initd, "rcS.local.new") && GONE(data, "init.sh.new"));

        /* a copy cut part-way (no space left): the files staged before it are removed too */
        struct rlimit old_lim, lim;
        getrlimit(RLIMIT_FSIZE, &old_lim);
        lim = old_lim;
        lim.rlim_cur = 1024;
        signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &lim);
        int cut_rc = ota_stage_files(files, n, 0);
        setrlimit(RLIMIT_FSIZE, &old_lim);
        assert(cut_rc != 0);
        assert(GONE(initd, "rcS.local.new") && GONE(data, "rcS.local.new") && GONE(data, "init.sh.new") &&
               GONE(data, "remote_sync.new"));
        READ_BACK(initd, "rcS.local", got); assert(strcmp(got, "old boot hook") == 0);
        READ_BACK(data, "init.sh", got); assert(strcmp(got, "old init") == 0);

        /* complete: switched by rename, old versions kept as .bak, a reader of the old init.sh
         * (the running supervisor) still reads the old text */
        snprintf(path, sizeof(path), "%s/init.sh", data);
        FILE *running = fopen(path, "rb");
        assert(running);
        assert(ota_stage_files(files, n, 0) == 0);
        assert(ota_commit_files(files, n) == 0);
        READ_BACK(initd, "rcS.local", got); assert(strcmp(got, "new boot hook") == 0);
        READ_BACK(data, "rcS.local", got); assert(strcmp(got, "new boot hook") == 0);
        READ_BACK(data, "remote_sync", got); assert(strcmp(got, "new sync") == 0);
        READ_BACK(data, "init.sh", got); assert(strlen(got) == sizeof(big));
        READ_BACK(initd, "rcS.local.bak", got); assert(strcmp(got, "old boot hook") == 0);
        READ_BACK(data, "rcS.local.bak", got); assert(strcmp(got, "old data hook") == 0);
        READ_BACK(data, "init.sh.bak", got); assert(strcmp(got, "old init") == 0);
        assert(GONE(data, "remote_sync.bak")); /* no earlier version: no backup */
        assert(GONE(data, "notes.txt") && GONE(data, "remote_ui"));
        size_t rn = fread(got, 1, sizeof(got) - 1, running);
        got[rn] = 0;
        fclose(running);
        assert(strcmp(got, "old init") == 0);
        struct stat sst;
        snprintf(path, sizeof(path), "%s/init.sh", data);
        assert(stat(path, &sst) == 0 && (sst.st_mode & 0111));
        assert(GONE(initd, "rcS.local.new") && GONE(data, "init.sh.new"));
#undef READ_BACK
#undef GONE
        char cmd[200];
        snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
        assert(system(cmd) == 0);
        printf("[+] Step 8 passed: boot hook and scripts staged all or none, switched by rename, old kept as .bak\n");
    }

    /* 10. Step 9: an update installed while the backup runs keeps that backup */
    {
        char dir[] = "/tmp/remote_ota_onbak_XXXXXX";
        assert(mkdtemp(dir) != NULL);
        char cur[128], neu[128], bak[128], lnk_dir[128], lnk[160], got[64];
        snprintf(cur, sizeof(cur), "%s/remote_ui", dir);
        snprintf(neu, sizeof(neu), "%s/remote_ui.new", dir);
        snprintf(bak, sizeof(bak), "%s/remote_ui.bak", dir);
        snprintf(lnk_dir, sizeof(lnk_dir), "%s/fallback", dir);
        snprintf(lnk, sizeof(lnk), "%s/remote_ui", lnk_dir);
        assert(mkdir(lnk_dir, 0755) == 0);
        assert(symlink(bak, lnk) == 0); /* how the supervisor starts the backup */
#define PUT(path, text) do { FILE *fp_ = fopen(path, "wb"); assert(fp_); fputs(text, fp_); fclose(fp_); } while (0)
#define GET(path) do { FILE *fp_ = fopen(path, "rb"); assert(fp_); size_t n_ = fread(got, 1, sizeof(got) - 1, fp_); \
            got[n_] = 0; fclose(fp_); } while (0)
        /* running the backup (through its link): the failing binary is replaced, the backup kept */
        PUT(cur, "failing binary"); PUT(bak, "good backup"); PUT(neu, "new binary");
        assert(ota_install_binary(neu, cur, bak, lnk) == 0);
        GET(cur); assert(strcmp(got, "new binary") == 0);
        GET(bak); assert(strcmp(got, "good backup") == 0);
        assert(access(neu, F_OK) != 0);

        /* running the installed binary: it becomes the backup, as before */
        PUT(neu, "newer binary");
        assert(ota_install_binary(neu, cur, bak, cur) == 0);
        GET(cur); assert(strcmp(got, "newer binary") == 0);
        GET(bak); assert(strcmp(got, "new binary") == 0);

        /* this test program is neither: same as above */
        PUT(neu, "newest binary");
        assert(ota_install_binary(neu, cur, bak, "/proc/self/exe") == 0);
        GET(bak); assert(strcmp(got, "newer binary") == 0);
#undef PUT
#undef GET
        unlink(lnk); rmdir(lnk_dir); unlink(cur); unlink(bak); rmdir(dir);
        printf("[+] Step 9 passed: an update installed while the backup runs keeps the backup\n");
    }

    test_backup_without_link();
    test_unpack_image();
    test_install_themes();
    test_failed_image_cleanup();
    test_unpack_fallback();
    test_unpack_bin_busybox();
    test_unpack_dirty_pkg_dir();

    /* Clean up */
    unlink("/tmp/remote_ui.ota.gz");
    unlink("/tmp/remote_ui.ota.meta");

    printf("\n[SUCCESS] All RF OTA idempotency, retransmission, and resume tests passed!\n");
    return 0;
}
