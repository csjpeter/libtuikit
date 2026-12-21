#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-12-03
# Fails on a sleep, a counted poll loop, a limit at a wait or a wait for a quiet machine in the tests.
#
# policies/testing-model.md, "Wait for a condition, not for a clock", and
# test-strategies-model.md, pattern 3: the helper (tests/common/wait.h) is the
# only place that sleeps, and no wait is given a number.  Accepted
# beside it, each with its reason:
#   functional/cap_common.h  cap_wait_for: the capability tests share no code
#
# It first shows that it can fail: a planted usleep, a planted counted loop, a
# planted limit and a planted quiet wait in a scratch tree are all found.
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
            /(^|[^A-Za-z0-9_])(sleep|usleep|nanosleep|clock_nanosleep) *\(/ { print f ":" NR ": a sleep" }
            { call = $0; gsub(/PTY_REGION\([^)]*\)/, "REGION", call) }   # a width is no limit
            call ~ /(pty_wait_[a-z_]+|ASSERT_WAIT_[A-Z_]+|ASSERT_EXIT_STATUS|test_wait_[a-z]+|cap_wait_for|tpair_read_until) *\(.*, *[0-9][0-9][0-9]+\)/ { print f ":" NR ": a limit at a wait" }
            /wait_for_quiet|wait_quiet/ { print f ":" NR ": a wait for a quiet machine" }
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
printf 'void h(void) {\n    pty_wait_for(s, "x", 3000);\n    wait_for_quiet_machine("x");\n    ASSERT_WAIT_REGION(s, PTY_REGION(0, 0, 1, 200), row, TEST_NO_LIMIT);\n}\n' > "$FIX/unit/limit.c"
found="$(scan "$FIX")"
grep -q '^unit/limit.c:2: a limit at a wait$' <<< "$found" && pass "a planted limit is found" || fail "planted limit missed: $found"
grep -q '^unit/limit.c:3: a wait for a quiet machine$' <<< "$found" && pass "a planted quiet wait is found" || fail "planted quiet wait missed: $found"
grep -q '^unit/planted.c:2: a sleep$' <<< "$found" && pass "a planted usleep is found" || fail "planted usleep missed: $found"
grep -q '^unit/loop.c:2: a counted poll loop$' <<< "$found" && pass "a planted counted loop is found" || fail "planted loop missed: $found"

grep -q '^unit/limit.c:4:' <<< "$found" && fail "a region width taken for a limit: $found" || pass "a region width is no limit"
found="$(scan "$SRC/tests")"
[ -z "$found" ] && pass "no wait outside the helpers" || fail "waits outside the helpers (use tests/common/wait.h):
$found"

echo "$run checks, $failed failed"
[ "$failed" -eq 0 ]
