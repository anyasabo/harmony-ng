#!/usr/bin/env python3
"""
Tx.wait_quiet() of tests/test_ir_hold.py, without a daemon.

wait_quiet() returns the frames after the transmitter is quiet. The quiet time must start at the
first new frame: on a loaded machine, the first frame of a send came more than 0.45 s after
mark(), and wait_quiet() returned no frames (test_ir_press_frames, "Pronto once only: S ()").
"""

import os
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_ir_hold import Tx  # noqa: E402


class FakeHub:
    def __init__(self, mock_dir):
        self.mock_dir = mock_dir


def append_frame(mock_dir, start_us, payload):
    """One frame as the mock transmitter writes it: a log line and the raw bytes"""
    with open(os.path.join(mock_dir, "i2s_tx"), "ab") as f:
        f.write(payload)
    with open(os.path.join(mock_dir, "i2s_tx_log"), "a") as f:
        f.write("%d %d %d\n" % (start_us, len(payload), 1000))


def main():
    failed = 0

    def check(cond, name, detail=""):
        nonlocal failed
        print("  %s %s%s" % ("PASS" if cond else "FAIL", name, "" if cond or not detail else ": " + detail))
        if not cond:
            failed += 1

    print("[-] Tx.wait_quiet()")
    with tempfile.TemporaryDirectory(prefix="hng_tx_wait_") as d:
        append_frame(d, 0, b"\x01\x02")
        tx = Tx(FakeHub(d))
        tx.mark()

        # the first new frame comes after more than the quiet time
        timer = threading.Timer(0.6, append_frame, (d, 1000, b"\x03\x04"))
        timer.start()
        t0 = time.monotonic()
        fr = tx.wait_quiet(quiet=0.3, timeout=5.0)
        took = time.monotonic() - t0
        timer.join()
        check(len(fr) == 1 and fr[0].start == 1000, "a late first frame is returned",
              "%d frame(s) after %.2f s" % (len(fr), took))

        # nothing new: an empty list after the timeout
        tx.mark()
        t0 = time.monotonic()
        fr = tx.wait_quiet(quiet=0.3, timeout=1.0)
        took = time.monotonic() - t0
        check(fr == [] and 0.9 <= took < 2.0, "no frame: an empty list at the timeout",
              "%d frame(s) after %.2f s" % (len(fr), took))

    if failed:
        print("[!] test_ir_tx_wait: %d check(s) failed" % failed)
        sys.exit(1)
    print("[+] test_ir_tx_wait passed")


if __name__ == "__main__":
    main()
