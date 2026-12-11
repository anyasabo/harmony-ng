#!/usr/bin/env python3
"""build_kernel6.sh KERNEL_DEBUG=1: a debug kernel for a RAM boot, with the Hub's own system.

build/kernel6/debug.config goes over harmony_hub.config. The image holds the flash image's init
(built with HARMONY_DEBUG_MODULES, which binds the initramfs's modules over the root file
system's) and the Hub's modules of the debug kernel. The kernel build cannot run here: the test
reads the files, and runs the fragment check of build_kernel6.sh on small files.
"""

from __future__ import annotations

import pathlib
import subprocess
import tempfile
import unittest

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
KDIR = REPO_DIR / "build" / "kernel6"
BUILD = REPO_DIR / "build" / "build_kernel6.sh"


def fragment(path: pathlib.Path) -> dict[str, str]:
    opts = {}
    for line in path.read_text().splitlines():
        if line.startswith("CONFIG_"):
            k, _, v = line.partition("=")
            opts[k] = v
        elif line.startswith("# CONFIG_") and line.endswith(" is not set"):
            opts[line[2:].split()[0]] = "n"
    return opts


class DebugFragment(unittest.TestCase):
    def test_debug_kernel_has_its_own_release_and_symbols(self):
        opts = fragment(KDIR / "debug.config")
        self.assertEqual(opts["CONFIG_LOCALVERSION"], '"-harmony-debug"')
        self.assertNotEqual(fragment(KDIR / "harmony_hub.config")["CONFIG_LOCALVERSION"], opts["CONFIG_LOCALVERSION"])
        for o in ("CONFIG_KALLSYMS", "CONFIG_DEBUG_INFO_DWARF_TOOLCHAIN_DEFAULT", "CONFIG_SLUB_DEBUG_ON",
                  "CONFIG_DEBUG_LIST", "CONFIG_DEBUG_KMEMLEAK", "CONFIG_PROVE_LOCKING", "CONFIG_PERF_EVENTS"):
            self.assertEqual(opts.get(o), "y", o)

    def test_panic_settings_of_the_hub_stay(self):
        # a debug kernel that does not reset on an oops gives no crash record to rc.sh
        self.assertNotIn("CONFIG_PANIC_ON_OOPS", fragment(KDIR / "debug.config"))
        self.assertNotIn("CONFIG_PANIC_TIMEOUT", fragment(KDIR / "debug.config"))


class BuildOrder(unittest.TestCase):
    def test_debug_build_stops_before_the_flash_images(self):
        text = BUILD.read_text()
        debug = text.index('if [ "$KERNEL_DEBUG" = 1 ]; then\n    echo "=== Building the debug image ==="')
        self.assertLess(text.index('tar -czf "$OUT_DIR/kernel6-modules.tgz"'), debug, "the modset exists")
        self.assertLess(debug, text.index('echo "=== Building the flash image ==="'))
        self.assertIn("exit 0\nfi\n", text[debug:text.index('echo "=== Building the flash image ==="')])
        self.assertIn("-DHARMONY_DEBUG_MODULES", text[debug:])
        self.assertIn("build/output/kernel6-debug", text)

    def test_init_binds_the_modules_before_the_switch(self):
        text = (KDIR / "init.c").read_text()
        bind = text.index('mount("/lib/modules", "/newroot/lib/modules", NULL, MS_BIND, NULL)')
        self.assertLess(text.index("#ifdef HARMONY_DEBUG_MODULES"), bind)
        self.assertLess(bind, text.index('if (chdir("/newroot") != 0'))

    def test_usb_storage_boot_gets_the_modules_too(self):
        # usb_storage.sh runs chrooted in /rom and loads the USB drivers before the switch
        text = (KDIR / "init.c").read_text()
        start = text.index("static int usb_storage(void)")
        body = text[start:text.index("\n}\n", start)]
        self.assertIn('const char *binds[] = { "/proc", "/sys", "/dev", "/lib/modules" };', body)
        self.assertNotIn("i < 3", body)
        self.assertNotIn("i = 2;", body)
        self.assertIn("dst[32]", body, "/rom/lib/modules does not fit in 16 bytes")


class FragmentCheck(unittest.TestCase):
    """The check that each option of the fragments survives olddefconfig."""

    def run_check(self, hub: str, debug: str, config: str) -> subprocess.CompletedProcess[str]:
        text = BUILD.read_text()
        funcs = text[text.index("fragment_opt() {"):text.index("check_fragment harmony_hub.config debug.config")]
        with tempfile.TemporaryDirectory() as d:
            p = pathlib.Path(d)
            (p / "harmony_hub.config").write_text(hub)
            (p / "debug.config").write_text(debug)
            (p / ".config").write_text(config)
            script = f"missing=0\n{funcs}check_fragment harmony_hub.config debug.config\ncheck_fragment debug.config ''\nexit $missing\n"
            return subprocess.run(["bash", "-c", script], cwd=d, capture_output=True, text=True, timeout=10)

    def test_debug_options_take_precedence(self):
        hub = "# CONFIG_KALLSYMS is not set\nCONFIG_LOCALVERSION=\"-harmony\"\nCONFIG_HZ_250=y\n"
        debug = "CONFIG_KALLSYMS=y\nCONFIG_LOCALVERSION=\"-harmony-debug\"\n"
        config = "CONFIG_KALLSYMS=y\nCONFIG_LOCALVERSION=\"-harmony-debug\"\nCONFIG_HZ_250=y\n"
        r = self.run_check(hub, debug, config)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_a_dropped_debug_option_fails(self):
        r = self.run_check("CONFIG_HZ_250=y\n", "CONFIG_PROVE_LOCKING=y\n", "CONFIG_HZ_250=y\n")
        self.assertEqual(r.returncode, 1)
        self.assertIn("CONFIG_PROVE_LOCKING=y not in .config", r.stderr)

    def test_without_debug_the_hub_fragment_is_checked_as_before(self):
        r = self.run_check("# CONFIG_KALLSYMS is not set\n", "", "CONFIG_KALLSYMS=y\n")
        self.assertEqual(r.returncode, 1)
        self.assertIn("CONFIG_KALLSYMS is still on", r.stderr)


if __name__ == "__main__":
    unittest.main()
