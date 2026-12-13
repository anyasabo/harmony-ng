#!/bin/sh
# Runs one test program with the mock hardware library (LD_PRELOAD), for `meson test`.
#
#   mock_run.sh [--mock-dir] [--mkdir PATH] [--role ROLE] LIBMOCK TEST [ARG...]
#
# --mock-dir: a new, empty HARMONY_MOCK_DIR for this test only, removed after it. The suite
#   scripts gave every test the same /tmp/harmony_mock, so two tests could not run at the same
#   time. Without it, HARMONY_MOCK_DIR is /tmp/harmony_mock, as in the suite scripts
#   (meson.build runs those tests alone).
# --role ROLE: HARMONY_MOCK_ROLE (for example "remote").
# --mkdir PATH: with --mock-dir, a folder that the test needs in the mock dir.
# A TEST that links AddressSanitizer needs libasan first in LD_PRELOAD, as in tests/suite.d.
set -eu

mock_dir=0
role=""
mkdirs=""
while [ $# -gt 0 ]; do
    case "$1" in
        --mock-dir) mock_dir=1; shift ;;
        --role) role=$2; shift 2 ;;
        --mkdir) mkdirs="$mkdirs $2"; shift 2 ;;
        *) break ;;
    esac
done
if [ -n "$mkdirs" ] && [ "$mock_dir" = 0 ]; then
    echo "mock_run.sh: --mkdir needs --mock-dir" >&2
    exit 2
fi
[ $# -ge 2 ] || { echo "usage: mock_run.sh [--mock-dir] [--mkdir PATH] [--role ROLE] LIBMOCK TEST [ARG...]" >&2; exit 2; }
lib=$1
shift

preload=$lib
asan=$(ldd "$1" 2>/dev/null | awk '/libasan/ {print $3}')
[ -n "$asan" ] && preload="$asan:$preload"

if [ "$mock_dir" = 1 ]; then
    dir=$(mktemp -d "${TMPDIR:-/tmp}/harmony_mock.XXXXXX")
    trap 'rm -rf "$dir"' EXIT
    export HARMONY_MOCK_DIR="$dir"
    for d in $mkdirs; do mkdir -p "$dir/$d"; done
fi
# The suite scripts set HARMONY_MOCK_DIR for every test, and some tests stop without it.
[ "$mock_dir" = 1 ] || export HARMONY_MOCK_DIR="${HARMONY_MOCK_DIR:-/tmp/harmony_mock}"
[ -n "$role" ] && export HARMONY_MOCK_ROLE="$role"
LD_PRELOAD=$preload "$@" &
child=$!
# dash does not run the EXIT trap when a signal stops it (a meson test timeout, Ctrl-C). The
# TERM and INT traps stop the test and exit, so the EXIT trap runs. The test runs in the background,
# because a shell runs a trap only after a foreground command ends.
trap 'kill -TERM "$child" 2>/dev/null; wait "$child"; exit 143' TERM
trap 'kill -INT "$child" 2>/dev/null; wait "$child"; exit 130' INT
wait "$child"
