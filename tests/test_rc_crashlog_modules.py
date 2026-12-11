#!/usr/bin/env python3
"""build/kernel6/rc.sh: each set of crash records comes with the module list of the boot that crashed.

An oops in a driver that is a module (ath9k, hci_uart, the Harmony drivers) gives addresses in
module space, and the base of each module changes from one boot to the next. The kernel has no
record of the bases in pstore, so rc.sh keeps the list of the running boot in
/data/harmony/crashlogs/.modules, and the next boot copies it next to the records that it saves
and then deletes it.
The blocks of rc.sh run in sh with the pstore folder, the data folder and /proc/modules in a
temporary directory.
"""

from __future__ import annotations

import pathlib
import subprocess
import tempfile
import unittest

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
RC = REPO_DIR / "build" / "kernel6" / "rc.sh"

PROC_MODULES = (
    "ath9k 98304 0 - Live 0xc0280000\n"
    "ath9k_hw 393216 1 ath9k, Live 0xc0200000\n"
    "hci_uart 32768 0 - Live 0xc0100000\n"
)


def block(start_marker: str, end_marker: str) -> str:
    text = RC.read_text()
    start = text.index(start_marker)
    end = text.index(end_marker, start)
    return text[start:end]


class CrashlogModules(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.tmp.name)
        (self.root / "pstore").mkdir()
        (self.root / "data/harmony").mkdir(parents=True)
        self.crashlogs = self.root / "data/harmony/crashlogs"
        (self.root / "proc_modules").write_text(PROC_MODULES)

    def tearDown(self):
        self.tmp.cleanup()

    def run_block(self, text: str) -> str:
        text = (
            text.replace("/sys/fs/pstore", str(self.root / "pstore"))
            .replace("/data/harmony", str(self.root / "data/harmony"))
            .replace("/proc/modules", str(self.root / "proc_modules"))
        )
        # pstore is already "mounted": the folder holds the records
        script = "mount() { return 0; }\n" + text
        out = subprocess.run(["sh", "-c", script], capture_output=True, text=True, timeout=10)
        self.assertEqual(out.returncode, 0, out.stderr)
        return out.stdout

    def save_records(self) -> str:
        return self.run_block(block("C=/data/harmony/crashlogs\n", "echo 1 > /proc/sys/vm/overcommit_memory"))

    def save_module_list(self) -> str:
        return self.run_block(
            "C=/data/harmony/crashlogs\n"
            + block("# The module list of this boot", "_dropbear_auth_flags() {")
        )

    def test_module_list_keeps_name_size_and_base(self):
        self.save_module_list()
        self.assertEqual(
            (self.crashlogs / ".modules").read_text(),
            "ath9k 98304 0xc0280000\nath9k_hw 393216 0xc0200000\nhci_uart 32768 0xc0100000\n",
        )

    def test_a_boot_that_crashes_before_its_list_leaves_none(self):
        self.save_module_list()  # boot 1 runs to the end
        self.save_records()  # boot 2 starts (no records): the list of boot 1 goes
        (self.root / "pstore/dmesg-ramoops-0").write_text("Oops in ath9k probe\n")  # boot 2 crashes early
        self.save_records()  # boot 3
        self.assertTrue((self.crashlogs / "1-dmesg-ramoops-0.txt").exists())
        self.assertFalse((self.crashlogs / "1-modules.txt").exists(), "not the list of boot 1")

    def test_a_new_list_replaces_the_old_one_and_leaves_no_temporary_file(self):
        self.save_module_list()
        (self.root / "proc_modules").write_text("ath9k 98304 0 - Live 0xc0300000\n")
        self.save_module_list()
        self.assertEqual((self.crashlogs / ".modules").read_text(), "ath9k 98304 0xc0300000\n")
        self.assertEqual(sorted(p.name for p in self.crashlogs.iterdir()), [".modules"])

    def test_records_come_with_the_module_list_of_the_boot_that_crashed(self):
        self.save_module_list()  # the boot that crashes
        (self.root / "pstore/dmesg-ramoops-0").write_text("Oops\n")
        (self.root / "proc_modules").write_text("ath9k 98304 0 - Live 0xc0300000\n")  # the next boot
        self.save_records()
        self.assertEqual((self.crashlogs / "1-dmesg-ramoops-0.txt").read_text(), "Oops\n")
        self.assertIn("ath9k 98304 0xc0280000", (self.crashlogs / "1-modules.txt").read_text())

    def test_records_without_a_module_list(self):
        (self.root / "pstore/console-ramoops-0").write_text("log\n")
        self.save_records()
        self.assertTrue((self.crashlogs / "1-console-ramoops-0.txt").exists())
        self.assertFalse((self.crashlogs / "1-modules.txt").exists())

    def test_old_module_lists_go_with_their_records(self):
        for _ in range(6):  # six boots that crash after they saved their lists
            self.save_module_list()
            (self.root / "pstore/dmesg-ramoops-0").write_text("Oops\n")
            self.save_records()
        self.assertFalse((self.crashlogs / "1-modules.txt").exists(), "the five newest sets are kept")
        self.assertTrue((self.crashlogs / "6-modules.txt").exists())


if __name__ == "__main__":
    unittest.main()
