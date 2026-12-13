/*
 * net_find_usb_eth_interface_ex() (hub_network_util.c) on a sysfs tree shaped as the kernel
 * builds it: the "device" link of a network interface is relative ("../../../1-1.2:1.0"), so its
 * text names no bus. A USB adapter left as eth0 (plugged in again with its driver loaded) is
 * taken; an onboard eth0 (no bInterfaceClass) is not; an eth2 wins over a USB eth0.
 *
 * Build: gcc -DNET_SYSFS='"class/net"' -Ipayload/source tests/test_usb_eth_ifname.c
 *        payload/source/hub_network_util.c payload/source/wifi_config.c payload/source/cJSON.c -ldl -lm
 * NET_SYSFS is relative to the test folder: see test_enter_tmpdir() in test_tmpdir.h.
 */
#include "test_tmpdir.h"
#include "hub_network_util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

/* what wifi_config.c and the onboard check link against (as test_net_source_local.c) */
const char *config_store_path(const char *name) { return name; }
int write_file_content(const char *p, const char *c) { (void)p; (void)c; return -1; }
char *read_file_text_alloc(const char *p, size_t m, size_t *l) { (void)p; (void)m; if (l) *l = 0; return NULL; }

static int failures;
#define CHECK(c, m) do { if (!(c)) { failures++; fprintf(stderr, "  FAIL %s\n", m); } else fprintf(stderr, "  PASS %s\n", m); } while (0)

/* a step of the tree setup: stop the test when it fails */
static void step(int rc, const char *what) {
    if (rc != 0) { perror(what); exit(1); }
}

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    step(f ? 0 : -1, path);
    fputs(text, f);
    step(fclose(f), path);
}

/* class/net/eth0, a link to the network folder of a device */
static void link_eth0(const char *target) {
    step(unlink(NET_SYSFS "/eth0") != 0 && errno != ENOENT, NET_SYSFS "/eth0");
    step(symlink(target, NET_SYSFS "/eth0"), NET_SYSFS "/eth0");
}

static const char *found(void) {
    static char name[32];
    name[0] = '\0';
    int onboard = 0;
    if (!net_find_usb_eth_interface_ex(name, sizeof(name), &onboard)) return "";
    return name;
}

int main(void) {
    char dir[256];
    step(test_enter_tmpdir(dir, sizeof(dir), "usb_eth_ifname"), "test folder");
    /* devices as sysfs has it: class/net/eth0 is itself a link into the device tree, and its
     * "device" link is relative to that folder (no "usb" in its text) */
    step(test_mkdirs(NET_SYSFS, 0755), NET_SYSFS);
    step(test_mkdirs("devices/usb1/1-1/1-1:1.0/net/eth0", 0755), "usb device");
    step(test_mkdirs("devices/platform/19000000.eth/net/eth0", 0755), "platform device");
    put("devices/usb1/1-1/1-1:1.0/bInterfaceClass", "ff\n");
    step(symlink("../../../1-1:1.0", "devices/usb1/1-1/1-1:1.0/net/eth0/device"), "usb device link");
    step(symlink("../../../19000000.eth", "devices/platform/19000000.eth/net/eth0/device"), "platform device link");

    /* eth0 on the USB adapter */
    link_eth0("../../devices/usb1/1-1/1-1:1.0/net/eth0");
    CHECK(strcmp(found(), "eth0") == 0, "a USB adapter left as eth0 is found");

    /* an onboard eth0 is not a USB adapter */
    link_eth0("../../devices/platform/19000000.eth/net/eth0");
    CHECK(strcmp(found(), "") == 0, "an onboard eth0 is not taken");

    /* a renamed adapter wins over a USB eth0 */
    link_eth0("../../devices/usb1/1-1/1-1:1.0/net/eth0");
    step(test_mkdirs(NET_SYSFS "/eth2", 0755), NET_SYSFS "/eth2");
    CHECK(strcmp(found(), "eth2") == 0, "eth2 before a USB eth0");

    CHECK(test_leave_tmpdir(dir) == 0, "test folder removed");
    if (failures) { fprintf(stderr, "[-] test_usb_eth_ifname: %d failed\n", failures); return 1; }
    fprintf(stderr, "[+] test_usb_eth_ifname: all passed\n");
    return 0;
}
