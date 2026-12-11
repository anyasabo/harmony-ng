#!/usr/bin/env python3
"""The Linux 6.18 Hub kernel: each release has the files that decode a crash record.

A crash record (rc.sh saves pstore to /data/harmony/crashlogs) has only addresses. They decode to
a file and a line with the vmlinux of the same flash image and the unstripped modules
(build/build_kernel6.sh writes kernel6-debug.tar.xz). The kernel build itself cannot run here,
so this test reads the files that make the archive and ship it.
"""

from __future__ import annotations

import pathlib
import unittest

try:
    import yaml
except ImportError:  # CI installs PyYAML (ci.yml); a local run without it skips the release test
    yaml = None

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
FRAGMENT = REPO_DIR / "build" / "kernel6" / "harmony_hub.config"
BUILD = REPO_DIR / "build" / "build_kernel6.sh"
RELEASE = REPO_DIR / ".github" / "workflows" / "release.yml"


class KernelDebugAsset(unittest.TestCase):
    def test_fragment_turns_on_debug_information(self):
        lines = FRAGMENT.read_text().splitlines()
        self.assertIn("CONFIG_DEBUG_INFO_DWARF_TOOLCHAIN_DEFAULT=y", lines)
        self.assertNotIn("CONFIG_DEBUG_INFO_NONE=y", lines)

    def test_archive_holds_the_flash_image_vmlinux(self):
        text = BUILD.read_text()
        flash = text.index('build_with_initramfs "$WORK/flash.list"')
        archive = text.index("cp vmlinux System.map debug/")
        # the initramfs test and recovery images link vmlinux again: the copy must come first
        self.assertLess(flash, archive)
        self.assertLess(archive, text.index('build_with_initramfs "$WORK/initramfs.list"'))
        self.assertLess(archive, text.index('[ -n "$BUSYBOX" ] || exit 0'), "a build with no BusyBox stops there")
        self.assertIn('"$OUT_DIR/kernel6-debug.tar.xz"', text)
        self.assertIn("> debug/BUILD", text)

    def test_archive_modules_are_installed_unstripped(self):
        text = BUILD.read_text()
        start = text.index("cp vmlinux System.map debug/")
        end = text.index("kernel6-debug.tar.xz", start)
        self.assertIn("modules_install", text[start:end])
        self.assertNotIn("INSTALL_MOD_STRIP", text[start:end])

    def test_build_version_names_the_commit(self):
        text = BUILD.read_text()
        self.assertNotIn("KBUILD_BUILD_VERSION=1\n", text)
        self.assertIn('KBUILD_BUILD_VERSION="${KBUILD_BUILD_VERSION:-1}"', text)

    @unittest.skipIf(yaml is None, "PyYAML is not installed")
    def test_release_ships_the_archive(self):
        wf = yaml.safe_load(RELEASE.read_text())
        steps = wf["jobs"]["build-kernel6"]["steps"]
        uploads = [s for s in steps if s.get("uses", "").startswith("actions/upload-artifact@")]
        debug = [s for s in uploads if s["with"]["name"] == "kernel6-debug"]
        self.assertEqual(len(debug), 1)
        self.assertEqual(debug[0]["with"]["path"], "build/output/kernel6/kernel6-debug.tar.xz")
        # a release asset of its own, not in the bundle (kernel6-images) or the OTA package
        images = [s for s in uploads if s["with"]["name"] == "kernel6-images"]
        self.assertNotIn("debug", images[0]["with"]["path"])
        text = RELEASE.read_text()
        self.assertIn('"${RELEASE_DIR}/kernel6-debug-v${VERSION}.tar.xz"', text)


if __name__ == "__main__":
    unittest.main()
