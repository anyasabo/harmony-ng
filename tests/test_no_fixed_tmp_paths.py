#!/usr/bin/env python3
"""No new fixed /tmp path in the Hub programs (payload/source).

The RAM files of hub_daemon, hub_rf and hub_util go through payload/source/harmony_tmp.h:
harmony_tmp_path(buf, sizeof(buf), "name"). The product build gives /tmp/name. The test build
reads HARMONY_TEST_TMP_DIR, and tests/hub_harness.py gives each test daemon its own folder, so
tests that run at the same time (the four quarters of tests/run_mock_suite.sh) do not share a
file. A fixed "/tmp/..." in the code goes around that: two test daemons write the same file.

This check finds each C string literal in payload/source that is "/tmp" or holds "/tmp/"
(comments do not count). A literal that must stay is in ALLOWED with the reason. It also checks
that each file name that bt_common.h gives to hub_daemon is a "/tmp/NAME" of hub_btstack.
"""

import os
import re
import sys

TESTS = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(os.path.dirname(TESTS), "payload", "source")

# Folders of payload/source that the check skips, with the reason
SKIPPED_DIRS = {
    "remote": "remote_ui runs on the remote, and no mock-suite test runs it next to another test",
    "hub_btstack": "hub_btstack's host tests give each path at compile time (tests/bt_fake_btstack.h), and no "
                   "mock-suite test runs it next to hub_daemon_test; bt_remote.c reads the activity files "
                   "through harmony_tmp.h",
}

# (file, literal) -> reason. Keep this list short: a new entry needs a reason that is true.
ALLOWED = {
    ("harmony_tmp.h", "/tmp"): "the folder of the product build",
    ("icon_pack.h", "/tmp/www"): "HARMONY_TMP_WWW: tests/hub_harness.py sets it at compile time for each build folder",
    ("plugin_mgr.h", "/tmp/plugins"): "HARMONY_PLUGINS_RUN_DIR: tests/hub_harness.py sets it at compile time for each "
                                      "build folder",
    ("plugin_mgr.c", "/tmp"): "PLUGIN_TMP_STATFS_PATH: the free RAM of the file system, not a file",
    ("plugin_mgr.c", "/tmp/p_unpack"): "tmp_name() adds the time, the pid and a counter: a new name for each call",
    ("plugin_mgr.c", "/tmp/plug_dl"): "tmp_name() adds the time, the pid and a counter: a new name for each call",
    ("plugin_mgr.c", "/tmp/p_dev"): "tmp_name() adds the time, the pid and a counter: a new name for each call",
    ("http_api_plugins.c", "/tmp/upload_%ld_%lx.tar.gz"): "a new name for each upload (the time and the thread)",
    ("net_action.c", "/tmp/hub_net.XXXXXX"): "mkdtemp(): a new folder for each call",
    ("custom_icon_registry.c", "/tmp/icon_push.XXXXXX"): "mkstemp(): a new file for each call; init.sh removes "
                                                         "/tmp/icon_push.* at boot",
    ("custom_icon_registry.c", "/tmp"): "the registry without a writable /data: TMPDIR, else /tmp",
    ("hub_key_channel.h", "/tmp/hub_daemon_keys.sock"): "the test daemon has no key channel without --key-socket "
                                                        "PATH, and hub_rf tests set g_rf_key_sock_path",
    ("wifi_config.h", "/tmp/harmony_wifi_test.lock"): "wifi_config_path(): HARMONY_WIFI_ROOT, else harmony_tmp.h",
    ("wifi_config.h", "/tmp/harmony_wifi_adapter"): "wifi_config_path(): HARMONY_WIFI_ROOT, else harmony_tmp.h",
    ("usb_wifi.h", "/tmp/harmony_usbwifi.state"): "wifi_config_path(): HARMONY_WIFI_ROOT, else harmony_tmp.h",
    ("http_api_ota.c", "/data/harmony/update.sh check '%s' '%s' >/tmp/update_check.log 2>&1"):
        "the output of update.sh, which runs only in the product build",
    ("http_api_ota.c", "/data/harmony/update.sh dev-list >/tmp/update_dev_list.log 2>&1"):
        "the output of update.sh, which runs only in the product build",
    ("http_api_ota.c", "Could not fetch the list of development builds (see /tmp/update_dev_list.log)"):
        "the message of the same product-only command",
    ("wifi_config.c", "/tmp/"): "the prefix that wifi_config_path() sends to harmony_tmp.h",
}


def string_literals(text):
    """(line number, value) of each string literal in C text, without comments and char literals"""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            end = text.find("*/", i + 2)
            i = n if end < 0 else end + 2
        elif text.startswith("//", i):
            end = text.find("\n", i)
            i = n if end < 0 else end
        elif c == "'":
            i += 1
            while i < n and text[i] != "'":
                i += 2 if text[i] == "\\" else 1
            i += 1
        elif c == '"':
            start = i
            i += 1
            while i < n and text[i] != '"':
                i += 2 if text[i] == "\\" else 1
            out.append((text.count("\n", 0, start) + 1, text[start + 1:i]))
            i += 1
        else:
            i += 1
    return out


def is_fixed_tmp(value):
    return value == "/tmp" or "/tmp/" in value


def findings(name, text):
    """(line number, literal) for each literal of text that is not allowed"""
    return [(line, value) for line, value in string_literals(text)
            if is_fixed_tmp(value) and (name, value) not in ALLOWED]


def self_test():
    """The check finds the forms that bypass the seam and passes the forms that use it"""
    bad = ['fopen("/tmp/x", "r");', 'unlink("/tmp");', '#define F "/tmp/activity_target"',
           'snprintf(c, n, "sh x >/tmp/x.log 2>&1");', 'char d[] = "/tmp/x.XXXXXX";']
    good = ['fopen(harmony_tmp_path(p, sizeof(p), "x"), "r");', '/* "/tmp/x" in a comment */',
            '// fopen("/tmp/x")', "char c = '\"'; f(\"/data/harmony/x\");", 'f("/tmpx");']
    missed = [s for s in bad if not findings("x.c", s)]
    wrong = [s for s in good if findings("x.c", s)]
    return missed, wrong


def bt_name_mismatches():
    """Names of bt_common.h that hub_btstack does not write as "/tmp/NAME": hub_daemon reaches
    hub_btstack's files through these names, and hub_btstack keeps its own fixed paths"""
    with open(os.path.join(SOURCE, "bt_common.h"), encoding="utf-8") as f:
        names = re.findall(r'^#define HUB_\w+_NAME "([^"]+)"', f.read(), re.M)
    bt_dir = os.path.join(SOURCE, "hub_btstack")
    paths = set()
    for f in sorted(os.listdir(bt_dir)):
        if f.endswith((".c", ".h")):
            with open(os.path.join(bt_dir, f), encoding="utf-8", errors="replace") as fh:
                paths.update(v for _, v in string_literals(fh.read()))
    return [n for n in names if "/tmp/" + n not in paths] if names else ["(no HUB_*_NAME in bt_common.h)"]


def main():
    missed, wrong = self_test()
    for s in missed:
        print("  FAIL the check does not find a fixed /tmp path in: %s" % s)
    for s in wrong:
        print("  FAIL the check finds a fixed /tmp path in: %s" % s)
    bad = 0
    used = set()
    for root, dirs, files in os.walk(SOURCE):
        dirs[:] = sorted(d for d in dirs if os.path.relpath(os.path.join(root, d), SOURCE) not in SKIPPED_DIRS)
        for f in sorted(files):
            if not f.endswith((".c", ".h")):
                continue
            path = os.path.join(root, f)
            rel = os.path.relpath(path, SOURCE)
            with open(path, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
            for _line, value in string_literals(text):
                if is_fixed_tmp(value) and (rel, value) in ALLOWED:
                    used.add((rel, value))
            for line, value in findings(rel, text):
                print('  FAIL payload/source/%s:%d: "%s"' % (rel, line, value))
                bad += 1
    bt_bad = bt_name_mismatches()
    for n in bt_bad:
        print('  FAIL bt_common.h names "%s", but hub_btstack has no "/tmp/%s"' % (n, n))
    stale = sorted(set(ALLOWED) - used)
    for rel, value in stale:
        print('  FAIL ALLOWED has an entry that is not in the code: %s "%s"' % (rel, value))
    if missed or wrong or bad or stale or bt_bad:
        print("[!] A fixed /tmp path in payload/source: use harmony_tmp_path() (payload/source/harmony_tmp.h), "
              "or add it to ALLOWED in %s with the reason" % os.path.basename(__file__))
        return 1
    print("[+] No fixed /tmp path in payload/source outside harmony_tmp.h and the allow list")
    return 0


if __name__ == "__main__":
    sys.exit(main())
