#!/usr/bin/env python3
"""Check that tests/meson.build runs the same tests as the bash groups that it converts.

tests/run_mock_suite.sh runs tests/suite.d/*.sh. tests/meson.build has a copy of the tests of
some of those groups. If a test is added to a group and not to meson.build, this check fails.

Usage: check_meson_tests.py [REPO_ROOT]
"""

import re
import sys
from pathlib import Path

GROUPS = ["01-unit-tests-a.sh", "26-unit-tests-b.sh"]

# One test run in a bash line: a binary from $BUILD_DIR, or a script from $SCRIPT_DIR.
RUN = re.compile(r'"\$(?:BUILD_DIR|SCRIPT_DIR)/(test_\w+)(\.(?:py|sh|mjs))?"')
# test_icon_pack.c and test_icon_pack.py have one name. Meson calls the C test test_icon_pack_c.
MESON_SUFFIX = re.compile(r"_c$")


def bash_tests(root: Path) -> set[str]:
    names = set()
    for group in GROUPS:
        for line in (root / "tests/suite.d" / group).read_text().splitlines():
            if line.lstrip().startswith("#"):
                continue
            # A line can compile and run: build_test ... -o "$BUILD_DIR/test_x" ... && "$BUILD_DIR/test_x".
            for command in re.split(r"&&|;", line):
                command = command.strip()
                # A compile names the binary after -o. An ASan line only looks up libasan.
                if (
                    command.startswith(("build_test", "ASAN_PRELOAD="))
                    or "--fixture" in command
                ):
                    continue
                # meson.build calls a shell script test_x.sh test_x_sh, apart from the C test test_x.
                names.update(
                    n + ("_sh" if ext == ".sh" else "")
                    for n, ext in RUN.findall(command)
                )
    return names


def meson_tests(root: Path) -> set[str]:
    text = (root / "tests/meson.build").read_text()
    # test('NAME', ...) and the {'name': 'NAME', ...} entries of the test lists
    names = re.findall(r"^\s*test\('(\w+)'|^\s*\{'name': '(\w+)'", text, re.MULTILINE)
    names = [a or b for a, b in names]
    return {MESON_SUFFIX.sub("", n) for n in names if n != "check_meson_tests"}


def main() -> int:
    root = Path(
        sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
    )
    bash, meson = bash_tests(root), meson_tests(root)
    for name in sorted(bash - meson):
        print(f"missing in tests/meson.build: {name}")
    for name in sorted(meson - bash):
        print(f"not in {' or '.join(GROUPS)}: {name}")
    return 1 if bash != meson else 0


if __name__ == "__main__":
    sys.exit(main())
