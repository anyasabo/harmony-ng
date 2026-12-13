#ifndef HARMONY_TMP_H
#define HARMONY_TMP_H

/*
 * The folder of the RAM files of the Hub programs (/tmp on the Hub): state that hub_daemon,
 * hub_rf, hub_btstack, hub_util and the scripts share, logs, sockets and marks.
 *
 *   char path[HARMONY_TMP_PATH_MAX];
 *   FILE *f = fopen(harmony_tmp_path(path, sizeof(path), HARMONY_TMP_ACTIVITY_TARGET), "r");
 *
 * The product build always gives "/tmp/<name>" and reads no environment. The test build
 * (TEST_HARNESS) reads HARMONY_TEST_TMP_DIR (unset or empty: /tmp), the way a test injects a
 * clock: tests/hub_harness.py gives each hub_daemon_test its own folder, so tests that run at
 * the same time (the four quarters of tests/run_mock_suite.sh) do not share these files. A child
 * process (a script that the daemon starts) inherits the variable and sees the same folder.
 *
 * Header only (static inline): each program and host test that compiles a user of it gets it
 * without a change to its build command.
 *
 * tests/test_no_fixed_tmp_paths.py fails on a new "/tmp/..." literal in payload/source: use this
 * function, or add the path to the allow list there with the reason.
 */

#include <stdio.h>
#include <stdlib.h>

/* Enough for /tmp and a test folder from tempfile.mkdtemp(dir="/tmp") with every name here */
#define HARMONY_TMP_PATH_MAX 256

/* Names that more than one program reads or writes: one spelling for each */
#define HARMONY_TMP_CURRENT_ACTIVITY "current_activity"   /* orchestrator.c writes; hub_rf, hub_btstack read */
#define HARMONY_TMP_ACTIVITY_TARGET "activity_target"     /* the activity of the running switch */
#define HARMONY_TMP_ACTIVITY_SWITCHES "activity_switches" /* the count of switches begun */
#define HARMONY_TMP_ACTIVITY_STATE "activity_state"       /* idle, starting, running or stopping */
#define HARMONY_TMP_SLEEP_TIMER "sleep_timer"             /* sleep_timer.c writes; hub_rf reads */
/* The remote image that hub_rf sends (rf_ota.c), with its manifest and signature: update.sh
 * fetch-remote-ota or hub_rf writes them, hub_daemon removes them at a channel change. The record
 * names the channel that the retained image was checked for. */
#define HARMONY_TMP_REMOTE_OTA_IMAGE "remote_ui.ota.gz"
#define HARMONY_TMP_REMOTE_OTA_MANIFEST "remote_manifest.json"
#define HARMONY_TMP_REMOTE_OTA_SIG "remote_manifest.json.sig"
#define HARMONY_TMP_REMOTE_OTA_RECORD "remote_ui.ota.channel"

static inline const char *harmony_tmp_dir(void) {
#ifdef TEST_HARNESS
    const char *t = getenv("HARMONY_TEST_TMP_DIR");
    if (t && t[0]) return t;
#endif
    return "/tmp";
}

/* "<folder>/<name>" in buf. A test folder too long for buf stops the test program: a cut path
 * would read or write another file. */
static inline const char *harmony_tmp_path(char *buf, size_t sz, const char *name) {
    int n = snprintf(buf, sz, "%s/%s", harmony_tmp_dir(), name);
    if (n < 0 || (size_t)n >= sz) {
        fprintf(stderr, "harmony_tmp_path: %s/%s does not fit in %zu bytes\n", harmony_tmp_dir(), name, sz);
        abort();
    }
    return buf;
}

#endif /* HARMONY_TMP_H */
