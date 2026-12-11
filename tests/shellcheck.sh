#!/bin/sh
# ShellCheck on each shell script of the repository: the files named *.sh and the files with a
# sh, ash or bash first line (rc.sh, rcS, recovery_init, ...), not the vendored BearSSL and not
# tools/unbrick_recovery/upload_recv.sh (a binary as echo lines, pinned by its SHA-256 in
# tools/bin/README.md), and not the generated Gradle wrappers (gradlew). CI runs
# this script (job lint-shell); run it the same way locally: tests/shellcheck.sh [FILE...].
# Other options through ShellCheck's own variable, e.g. SHELLCHECK_OPTS='-f gcc'.
#
# The version is here only. If the shellcheck on PATH (or $SHELLCHECK) is another version, the
# release is downloaded to build/tmp and its SHA-256 checked. The options are in .shellcheckrc
# and tests/suite.d/.shellcheckrc; device scripts carry "# shellcheck shell=busybox".
set -eu
REPO_ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
VERSION=0.12.0

SC=${SHELLCHECK:-shellcheck}
if ! "$SC" --version 2>/dev/null | grep -qx "version: $VERSION"; then
    case "$(uname -s).$(uname -m)" in
        Linux.x86_64) a=linux.x86_64 sum=28827970d4166f58329182a0593f506ea54b40e34f18414ff43392baff9dc754 ;;
        Linux.aarch64) a=linux.aarch64 sum=ce1d8583a588c1065afc6808ee2d80746d463228323281e625300b3c5df35491 ;;
        Darwin.x86_64) a=darwin.x86_64 sum=31b90f7479ff233e612e5a30b8120bd16194bc7453e9dfdbec40328ad791850a ;;
        Darwin.arm64) a=darwin.aarch64 sum=4ea9ce683eb2a3350fb87940161b0c2c15e5d98dff3f410860401c9c9664c11a ;;
        *) echo "tests/shellcheck.sh: no ShellCheck $VERSION release for $(uname -sm); install it" >&2; exit 1 ;;
    esac
    dir="$REPO_ROOT/build/tmp/shellcheck-v$VERSION"
    if [ ! -x "$dir/shellcheck" ]; then
        tarball="$REPO_ROOT/build/tmp/shellcheck-v$VERSION.$a.tar.xz"
        mkdir -p "$REPO_ROOT/build/tmp"
        curl -fsSL -o "$tarball" "https://github.com/koalaman/shellcheck/releases/download/v$VERSION/shellcheck-v$VERSION.$a.tar.xz"
        if command -v sha256sum >/dev/null 2>&1; then got=$(sha256sum < "$tarball"); else got=$(shasum -a 256 < "$tarball"); fi
        if [ "${got%% *}" != "$sum" ]; then
            echo "tests/shellcheck.sh: SHA-256 of $tarball is ${got%% *}, not $sum" >&2
            rm -f "$tarball"
            exit 1
        fi
        tar -xJf "$tarball" -C "$REPO_ROOT/build/tmp"
        rm -f "$tarball"
    fi
    SC="$dir/shellcheck"
fi

cd "$REPO_ROOT"
if [ $# -eq 0 ]; then
    # one file name per line: no file of the repository has a newline or a space in its name
    files=$(git ls-files -- ':!:build/vendor/' ':!:tools/unbrick_recovery/upload_recv.sh' ':!:*/gradlew' | while read -r f; do
        case "$f" in
            *.sh) echo "$f" ;;
            *.py|*.js|*.ts|*.c|*.h|*.json|*.md|*.png|*.yml|*.yaml) ;;
            *) if [ -f "$f" ] && head -n 1 "$f" 2>/dev/null | grep -qE '^#! ?/[^ ]*( +[^ ]*)?(sh|bash)( |$)'; then
                   echo "$f"
               fi ;;
        esac
    done)
    # shellcheck disable=SC2086 # the list splits at the newlines (see above)
    set -- $files
fi
exec "$SC" --severity=warning "$@"
