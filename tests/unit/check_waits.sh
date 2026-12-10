#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-12-03
# Fails on a sleep or a counted poll loop in the tests outside the wait helpers.
#
# policies/testing-model.md, "Wait for a condition, not for a clock": the
# helper (tests/common/wait.h) is the only place that sleeps.  Accepted
# beside it, each with its reason:
#   functional/cap_common.h  cap_wait_for: the capability tests share no code
#   common/faults.c          the delay of the opendir stub, a fault on demand
# functional/result.sh holds mock suites that hang or tick on purpose; their
# lengths are variables, and no test waits for them to end.
#
# It first shows that it can fail: a planted usleep and a planted counted
# loop in a scratch tree are both found.
#
# Usage: check_waits.sh <source dir> <scratch dir>
set -euo pipefail

SRC="$1"
FIX="$2/waits-$$"
case "$FIX" in
    /*/waits-[0-9]*) ;;
    *) echo "FAIL: unsafe fixture path: '$FIX'" >&2; exit 1 ;;
esac
cleanup() {
    case "$FIX" in
        /*/waits-[0-9]*) rm -rf "$FIX" ;;
    esac
}
trap cleanup EXIT

run=0 failed=0
pass() { run=$((run + 1)); echo "  PASS: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }

# scan <tests dir>: prints "file:line: what" for every finding.
scan() {
    ( cd "$1" && find . -name '*.c' -o -name '*.h' -o -name '*.sh' ) | sed 's|^\./||' | LC_ALL=C sort |
    while IFS= read -r f; do
        case "$f" in common/wait.h|functional/cap_common.h|unit/check_waits.sh) continue ;; esac
        awk -v f="$f" '
            f ~ /\.sh$/ {
                if ($0 ~ /(^|[;&|] *)[ \t]*sleep [0-9.]+/) print f ":" NR ": a fixed sleep"
                next
            }
            f == "common/faults.c" && /g_opendir_delay_ms \* 1000/ { next }
            /(^|[^A-Za-z0-9_])(sleep|usleep|nanosleep|clock_nanosleep) *\(/ { print f ":" NR ": a sleep" }
            /for *\(.*< *[0-9][0-9]+/ { loop = NR }
            loop && NR - loop <= 3 && /(^|[^A-Za-z0-9_])(poll|select|usleep|nanosleep) *\(/ {
                print f ":" loop ": a counted poll loop"; loop = 0
            }
        ' "$1/$f"
    done
}

mkdir -p "$FIX/unit"
printf 'void f(void) {\n    usleep(1000);\n}\n' > "$FIX/unit/planted.c"
printf 'void g(void) {\n    for (int i = 0; i < 500; i++) {\n        poll(0, 0, 10);\n    }\n}\n' > "$FIX/unit/loop.c"
found="$(scan "$FIX")"
grep -q '^unit/planted.c:2: a sleep$' <<< "$found" && pass "a planted usleep is found" || fail "planted usleep missed: $found"
grep -q '^unit/loop.c:2: a counted poll loop$' <<< "$found" && pass "a planted counted loop is found" || fail "planted loop missed: $found"

found="$(scan "$SRC/tests")"
[ -z "$found" ] && pass "no wait outside the helpers" || fail "waits outside the helpers (use tests/common/wait.h):
$found"

echo "$run checks, $failed failed"
[ "$failed" -eq 0 ]
