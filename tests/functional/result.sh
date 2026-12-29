#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-10-27
# Functional test: manage.sh writes build/result/<verb>.result in the one specified format.
#
# policies/manage-sh-model.md, "The integrator reads the output": test, pty,
# functional, valgrind and coverage write the file, deleted at the start,
# "running" while the suites run, final on every exit path; an unknown verb
# exits 2.
#
# Runs on a tree holding only manage.sh, with cmake, ctest, lcov, valgrind and
# pkg-config of our own first in PATH: the mocks are the only outside world.
#
# Usage: result.sh <source dir> <scratch dir>
set -euo pipefail

SRC="$1"
TMP="$2"
FIX="$TMP/result-$$"
case "$FIX" in
    /*/result-[0-9]*) ;;
    *) echo "FAIL: unsafe fixture path: '$FIX'" >&2; exit 1 ;;
esac

run=0 failed=0
pass() { run=$((run + 1)); echo "  PASS: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }
check() {   # <label> <command...>
    local label="$1"
    shift
    if "$@"; then pass "$label"; else fail "$label"; fi
}

cleanup() {
    case "$FIX" in
        /*/result-[0-9]*) rm -rf "$FIX" ;;
    esac
}
trap cleanup EXIT

mkdir -p "$FIX/tree" "$FIX/bin"
cp "$SRC/manage.sh" "$FIX/tree/manage.sh"
git -C "$FIX/tree" init -q
echo "build/" >> "$FIX/tree/.git/info/exclude"
git -C "$FIX/tree" add manage.sh
git -C "$FIX/tree" -c user.name=t -c user.email=t@example.org commit -q -m t

# cmake: succeeds, unless MOCK_CMAKE_FAIL is set.
cat > "$FIX/bin/cmake" <<'MOCK'
#!/usr/bin/env bash
[ -z "${MOCK_CMAKE_LOG:-}" ] || echo "$*" >> "$MOCK_CMAKE_LOG"
[ -z "${MOCK_CMAKE_FAIL:-}" ] || { echo "mock cmake: refusing" >&2; exit 3; }
MOCK
# pkg-config: libptytest is installed (WORKSPACE_LIBS=system).
cat > "$FIX/bin/pkg-config" <<'MOCK'
#!/usr/bin/env bash
exit 0
MOCK
cat > "$FIX/bin/valgrind" <<'MOCK'
#!/usr/bin/env bash
exit 0
MOCK
# ctest: the suites come from MOCK_unit, MOCK_pty, MOCK_functional (names
# separated by spaces); what a suite does is told by its name: "bad" fails
# with a count, "crash" and "slow" die, "script" prints a checker's summary,
# "silent" prints nothing, "hang" prints one line and then nothing more and
# never ends, "linger" ends and leaves a process behind (both read a FIFO that
# nobody writes).  While a suite runs, the result file's status is
# recorded in $FIX/seen.
cat > "$FIX/bin/ctest" <<MOCK
#!/usr/bin/env bash
FIX="$FIX"
MOCK
cat >> "$FIX/bin/ctest" <<'MOCK'
mode=run label="" re="" dir=""
while [ $# -gt 0 ]; do
    case "$1" in
        -N) mode=list ;;
        -L) label="$2"; shift ;;
        -R) re="$2"; shift ;;
        --test-dir) dir="$2"; shift ;;
    esac
    shift
done
if [ "$mode" = list ]; then
    echo "Test project /mock"
    n=0
    for l in unit pty functional; do
        case "$label" in *"$l"*) ;; *) continue ;; esac
        var="MOCK_$l"
        for s in ${!var:-}; do
            n=$((n + 1)); echo "  Test #$n: $l.$s"
        done
    done
    exit 0
fi
name="${re#^}"; name="${name%\$}"; name="${name//\\/}"
[ -z "${MOCK_RAN:-}" ] || echo "$name" >> "$MOCK_RAN"
if [ -n "${MOCK_GCDA:-}" ]; then
    # as an instrumented program: the notes in the build tree, the counters
    # under GCOV_PREFIX (MOCK_STRAY: pty's beside the notes, no environment)
    s="${name#*.}"; mkdir -p "$dir"; : > "$dir/$s.gcno"
    to="${GCOV_PREFIX:-}$dir"
    [ -z "${MOCK_STRAY:-}" ] || [ "${name%%.*}" != pty ] || to="$dir"
    mkdir -p "$to"; : > "$to/$s.gcda"
fi
res="$(ls -t "$FIX"/tree/build/result/*.result 2>/dev/null | head -n 1)"
[ -z "$res" ] || sed -n 's/^status: //p' "$res" >> "$FIX/seen"
case "$name" in
    *bad*)    echo "1: Assertions run:   9"; echo "1: Assertions failed:2"; exit 8 ;;
    *crash*)  echo "1: ***Exception: SegFault"; exit 8 ;;
    *slow*)   echo "1: ***Timeout"; exit 8 ;;
    *script*) echo "1: checked: 7, failed: 0"; exit 0 ;;
    *silent*) exit 0 ;;
    *hang*)   echo "1: started"; exec cat "$FIX/never" ;;
    *linger*) cat "$FIX/never" & echo "1: done"; exit 0 ;;
    *)        echo "1: Assertions run:   5"; echo "1: Assertions failed:0"; exit 0 ;;
esac
MOCK
# lcov: writes the file named by --output-file; a summary of MOCK_COV lines.
cat > "$FIX/bin/lcov" <<'MOCK'
#!/usr/bin/env bash
out=""
prev=""
for a in "$@"; do
    [ "$prev" = --output-file ] && out="$a"
    prev="$a"
done
[ -z "$out" ] || { mkdir -p "$(dirname "$out")"; : > "$out"; }
case "$1" in
    --summary) c="${MOCK_COV:-10}"; echo "  lines.......: $((c * 10))% ($c of 10 lines)" ;;
    --list) echo "mock listing" ;;
esac
MOCK
cat > "$FIX/bin/genhtml" <<'MOCK'
#!/usr/bin/env bash
exit 0
MOCK
# The code quality step of check (qa_levels.sh tests it).
cat > "$FIX/bin/devboard-cli" <<'MOCK'
#!/usr/bin/env bash
echo "static: 3 checks, 0 failed"
MOCK
chmod +x "$FIX/bin/"*
export PATH="$FIX/bin:$PATH"
export WORKSPACE_LIBS=system
M="$FIX/tree/manage.sh"
R="$FIX/tree/build/result"

# keys <file>: the keys of the header, in order.
header_keys() { sed -n '1,/^failed:/p' "$1" | sed 's/:.*//' | paste -sd' '; }
has() { grep -qx -e "$2" "$1"; }

echo "--- test: all suites pass"
export MOCK_unit="alpha script silent" MOCK_pty="pty1" MOCK_functional="fn1"
rc=0; "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "exit 0" || fail "exit $rc"
f="$R/test.result"
check "the file is there" test -f "$f"
check "the header keys, in order" test "$(header_keys "$f")" = "format verb commit started seconds exit status suites assertions failed"
has "$f" "format: manage-result/1" && pass "format line" || fail "format line"
has "$f" "verb: test" && pass "verb line" || fail "verb line"
has "$f" "exit: 0" && pass "exit line" || fail "exit line"
has "$f" "status: pass" && pass "status pass" || fail "status pass"
has "$f" "suites: 3" && pass "three suites" || fail "suites: $(grep '^suites' "$f")"
has "$f" "assertions: 13" && pass "assertions are summed (5 + 7 + 1)" || fail "assertions: $(grep '^assertions' "$f")"
has "$f" "failed: 0" && pass "failed 0" || fail "failed line"
grep -Eq '^commit: [0-9a-f]{7,}\+?$' "$f" && pass "commit line" || fail "commit: $(grep '^commit' "$f")"
grep -Eq '^started: [0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9:]{8}Z$' "$f" && pass "started is UTC ISO" || fail "started line"
grep -Eq '^suite: alpha pass 5 0 [0-9]+$' "$f" && pass "a suite with libptytest counts" || fail "alpha line"
grep -Eq '^suite: script pass 7 0 [0-9]+$' "$f" && pass "a checking script's counts" || fail "script line"
grep -Eq '^suite: silent pass 1 0 [0-9]+$' "$f" && pass "no counts: one assertion" || fail "silent line"
grep -qx running "$FIX/seen" && pass "the file said running while a suite ran" || fail "never running: $(cat "$FIX/seen")"
! grep -qx pass "$FIX/seen" && pass "and never an old pass" || fail "seen pass while running"

echo "--- test: a failed suite fails the verb, the others still run"
export MOCK_unit="alpha bad1 crash1 slow1 omega"
rc=0; "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && pass "exit non-zero ($rc)" || fail "exit 0"
f="$R/test.result"
has "$f" "status: fail" && pass "status fail" || fail "status: $(grep '^status' "$f")"
has "$f" "exit: $rc" && pass "exit line agrees with the exit code" || fail "exit line: $(grep '^exit' "$f")"
grep -Eq '^suite: bad1 fail 9 2 ' "$f" && pass "a failing suite: counts kept" || fail "bad1 line"
grep -Eq '^suite: crash1 crash 0 0 ' "$f" && pass "a crash" || fail "crash line"
grep -Eq '^suite: slow1 timeout 0 0 ' "$f" && pass "a timeout" || fail "timeout line"
grep -Eq '^suite: omega pass 5 0 ' "$f" && pass "the suite after the failures ran" || fail "omega line"
has "$f" "suites: 5" && pass "five suites" || fail "suites line"
has "$f" "failed: 2" && pass "failed is the sum" || fail "failed: $(grep '^failed' "$f")"

echo "--- test: a build failure is an error, an old result is gone"
export MOCK_unit="alpha"
"$M" test > "$FIX/o.log" 2>&1
has "$R/test.result" "status: pass" && pass "a pass to begin with" || fail "no pass"
rc=0; MOCK_CMAKE_FAIL=1 "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && pass "exit non-zero" || fail "exit 0"
f="$R/test.result"
has "$f" "status: error" && pass "status error, not the old pass" || fail "status: $(grep '^status' "$f")"
has "$f" "suites: 0" && pass "no suite" || fail "suites line"

echo "--- no suite found: an error"
export MOCK_unit=""
rc=0; "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && has "$R/test.result" "status: error" && pass "no tests: exit non-zero, status error" || fail "no tests accepted"

echo "--- pty and functional"
export MOCK_unit="alpha" MOCK_pty="p1 p2" MOCK_functional="f1"
"$M" pty > "$FIX/o.log" 2>&1 && has "$R/pty.result" "verb: pty" && has "$R/pty.result" "suites: 2" \
    && pass "pty: its suites only" || fail "pty result"
"$M" functional > "$FIX/o.log" 2>&1 && has "$R/functional.result" "verb: functional" && has "$R/functional.result" "suites: 1" \
    && pass "functional: its suites only" || fail "functional result"

echo "--- valgrind runs every unit suite and no other kind"
"$M" valgrind > "$FIX/o.log" 2>&1 && has "$R/valgrind.result" "verb: valgrind" && has "$R/valgrind.result" "suites: 1" \
    && grep -q '^suite: alpha ' "$R/valgrind.result" && pass "unit suites only" || fail "valgrind result"
# A PATH of its own, with the mocks and the tools manage.sh uses, but no valgrind.
mkdir -p "$FIX/min"
for t in bash git date mkdir rm mv sed awk grep cat dirname tee sort paste head ls tail setsid env sleep wc; do
    ln -s "$(command -v "$t")" "$FIX/min/$t"
done
for t in cmake ctest lcov pkg-config; do ln -s "$FIX/bin/$t" "$FIX/min/$t"; done
rc=0; PATH="$FIX/min" TUIKIT_TEST_WORKERS=1 "$M" valgrind > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && has "$R/valgrind.result" "status: error" && pass "a missing tool fails, no skip" || fail "missing valgrind did not fail"

echo "--- coverage: the raw counters per kind, no threshold, every suite once"
export MOCK_unit="alpha beta" MOCK_pty="p1" MOCK_functional="f1" MOCK_COV=10
export MOCK_GCDA=1 MOCK_RAN="$FIX/ran"
: > "$MOCK_RAN"
C="$FIX/tree/build/coverage"
rc=0; "$M" coverage > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "exit 0" || { fail "exit $rc"; cat "$FIX/o.log" >&2; }
f="$R/coverage.result"
has "$f" "status: pass" && pass "status pass" || fail "status: $(grep '^status' "$f")"
[ "$(grep -c '^scope: ' "$f")" -eq 3 ] && pass "three scope lines" || fail "scopes: $(grep '^scope' "$f")"
for k in unit functional pty; do
    has "$f" "scope: $k build/coverage/$k 10 10" && pass "$k scope line" || fail "$k scope: $(grep '^scope' "$f")"
done
[ ! -e "$C/external" ] && pass "no build/coverage/external" || fail "external directory left"
counters() { find "$C/$1" -name '*.gcda' -printf '%f\n' | sort | paste -sd' '; }
for k in "unit alpha.gcda beta.gcda" "functional f1.gcda" "pty p1.gcda"; do
    read -r kind want <<< "$k"
    [ "$(counters "$kind")" = "$want" ] && pass "$kind: the counters of its suites only" || fail "$kind: $(counters "$kind")"
done
[ -z "$(find "$FIX/tree/build/_coverage" -name '*.gcda')" ] && [ -n "$(find "$FIX/tree/build/_coverage" -name '*.gcno')" ] \
    && pass "one build tree with the notes, no counter left in it" || fail "build tree"
[ "$(sort "$MOCK_RAN" | paste -sd' ')" = "functional.f1 pty.p1 unit.alpha unit.beta" ] \
    && pass "every suite ran exactly once" || fail "ran: $(sort "$MOCK_RAN" | paste -sd' ')"
grep -Eq '^suite: unit/alpha pass ' "$f" && grep -Eq '^suite: pty/p1 pass ' "$f" \
    && grep -Eq '^suite: functional/f1 pass ' "$f" && pass "suites are named by kind" || fail "suite names"
has "$f" "suites: 4" && pass "four suites" || fail "suites: $(grep '^suites' "$f")"
MOCK_COV=1 "$M" coverage > "$FIX/o.log" 2>&1 && rc=0 || rc=$?
[ "$rc" -eq 0 ] && has "$f" "status: pass" && pass "a low figure does not fail: no threshold" || fail "low figure: $rc"
! grep -Eq 'COVERAGE[A-Z_]*THRESHOLD|threshold [0-9]' "$M" && pass "manage.sh holds no threshold" || fail "a threshold in manage.sh"
MOCK_STRAY=1 "$M" coverage > "$FIX/o.log" 2>&1 && rc=0 || rc=$?
[ "$rc" -eq 0 ] && [ "$(find "$C/pty/_stray" -name '*.gcda' -printf '%f')" = "p1.gcda" ] \
    && pass "a counter written beside the objects goes to its kind" || fail "stray: $rc $(find "$C" -name '*.gcda')"
MOCK_unit="alpha bad1" "$M" coverage > "$FIX/o.log" 2>&1 && rc=0 || rc=$?
[ "$rc" -ne 0 ] && has "$f" "exit: $rc" && has "$f" "status: fail" && grep -Eq '^suite: unit/bad1 fail ' "$f" \
    && pass "a failing suite fails coverage and is listed" || fail "failing suite hidden"
unset MOCK_GCDA MOCK_RAN

echo "--- one number for the cores"
export MOCK_unit="alpha"
( unset TUIKIT_TEST_WORKERS; JOBS=3 MOCK_CMAKE_LOG="$FIX/cmake.args" "$M" test > "$FIX/o.log" 2>&1 )
grep -q -- '--parallel 3$' "$FIX/cmake.args" && pass "JOBS from the environment bounds the build" || fail "JOBS ignored"
: > "$FIX/cmake.args"
TUIKIT_TEST_WORKERS=5 JOBS=3 MOCK_CMAKE_LOG="$FIX/cmake.args" "$M" test > "$FIX/o.log" 2>&1
grep -q -- '--parallel 5$' "$FIX/cmake.args" && pass "TUIKIT_TEST_WORKERS goes first" || fail "TUIKIT_TEST_WORKERS ignored"

echo "--- names: the inner loop"
export MOCK_unit="alpha beta bad1" MOCK_pty="p1" MOCK_functional="f1"
f="$R/test.result"
"$M" test alpha beta bad1 > "$FIX/o.log" 2>&1 || true
cp "$f" "$FIX/whole.result"
has "$f" "suites: 3" && pass "names that are the whole kind write the result" || fail "whole named run"
rc=0; "$M" test alpha > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && has "$FIX/o.log" "named run: 1 passed, 0 failed" && pass "one name: its own summary line" || fail "one name: $rc"
check "a partial run leaves the whole result" cmp -s "$f" "$FIX/whole.result"
rc=0; "$M" test '*a*' > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && has "$FIX/o.log" "named run: 2 passed, 1 failed" && pass "a glob chooses every match" || fail "glob: $rc"
rc=0; "$M" test nonesuch > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 2 ] && has "$FIX/o.log" "alpha" && pass "an unknown name: 2, the names printed" || fail "unknown name: $rc"
# --list builds nothing (TUI-188): the names are read from the declarations and
# the sources, in a clone with no build directory, and no build tool runs.
FR="$FIX/fresh"
mkdir -p "$FR/tests/unit" "$FIX/refuse"
cp "$SRC/manage.sh" "$FR/manage.sh"
git -C "$FR" init -q
git -C "$FR" add manage.sh
git -C "$FR" -c user.name=t -c user.email=t@example.org commit -q -m t
cat > "$FR/tests/CMakeLists.txt" <<'DECL'
project_test(unit alpha  SOURCES unit/alpha.c)
project_test(unit beta   SCRIPT unit/beta.sh ARGS x)
project_test(unit bad1   SOURCES unit/bad1.c TIMEOUT 5)
project_test(pty p1 SOURCES pty/p1.c)
project_test(functional cap-f1 SOURCES functional/cap_f1.c LIB tuikit)
DECL
printf 'static const TestCase tests[] = {\n    TEST_CASE(test_one),\n    TEST_CASE(test_two), TEST_CASE(test_three),\n};\n' > "$FR/tests/unit/alpha.c"
mkdir -p "$FR/tests/pty"; : > "$FR/tests/pty/p1.c"
printf 'TEST_CASE(test_bad)\n' > "$FR/tests/unit/bad1.c"
for t in cmake ctest cc gcc make ninja; do
    printf '#!/bin/sh\necho "%s $*" >> "%s/tools.log"\nexit 9\n' "$t" "$FIX" > "$FIX/refuse/$t"
    chmod +x "$FIX/refuse/$t"
done
rc=0; ( cd "$FR" && PATH="$FIX/refuse:$PATH" ./manage.sh test --list ) > "$FIX/o.log" 2> "$FIX/e.log" || rc=$?
[ "$rc" -eq 0 ] && [ "$(paste -sd' ' "$FIX/o.log")" = "alpha alpha:test_one alpha:test_two alpha:test_three beta bad1 bad1:test_bad" ] \
    && pass "--list: every name, SUITE:TEST included, from the sources" \
    || { fail "--list: $rc"; cat "$FIX/o.log" "$FIX/e.log" >&2; }
[ -z "$(find "$FR" -maxdepth 1 -name 'build*')" ] && pass "--list: no build directory appeared" \
    || { fail "--list made a build*/"; ls -d "$FR"/build*; }
[ ! -e "$FIX/tools.log" ] && pass "--list: no build tool ran" || { fail "--list ran a tool"; cat "$FIX/tools.log"; }
rc=0; ( cd "$FR" && PATH="$FIX/refuse:$PATH" ./manage.sh pty --list ) > "$FIX/o.log" 2> "$FIX/e.log" || rc=$?
[ "$rc" -eq 0 ] && [ "$(paste -sd' ' "$FIX/o.log")" = "p1" ] && pass "--list: another verb" \
    || { fail "pty --list: $rc"; cat "$FIX/o.log" "$FIX/e.log" >&2; }
# The run accepts the SUITE:TEST names that --list prints.
cp -r "$FR/tests" "$FIX/tree/"
rc=0; ( cd "$FIX/tree" && "$M" test 'alpha:test_two' ) > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && has "$FIX/o.log" "named run: 1 passed, 0 failed" && pass "SUITE:TEST runs its suite" || fail "SUITE:TEST: $rc"

echo "--- a child is waited for by silence"
# The hanging suite never ends by itself: only the watcher can end it.  A limit
# of 0 has passed at the first look (test-strategies-model.md, pattern 5); the
# ceiling stays far away, so the idle limit alone can fire.
mkfifo "$FIX/never"
export MOCK_unit="hang1"
f="$R/test.result"
rc=0; ITEM_IDLE_S=0 ITEM_GRACE_S=0 "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && pass "the silent suite is killed, not waited for" || fail "silence: exit $rc"
grep -Eq '^suite: hang1 timeout ' "$f" && pass "it is a timeout in the result" || fail "hang1: $(grep hang1 "$f")"
grep -q 'unit.hang1 printed nothing for 0 s (idle limit); killed' "$FIX/o.log" \
    && pass "the log names the program and the limit" || { fail "no line"; cat "$FIX/o.log" >&2; }
export MOCK_unit="alpha linger1"
rc=0; ITEM_GRACE_S=0 "$M" test > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && grep -Eq '^suite: linger1 pass ' "$f" && grep -q 'unit.linger1 ended and left processes behind' "$FIX/o.log" \
    && pass "a left-over process is named, not waited for" || fail "linger1: $(grep linger1 "$f" "$FIX/o.log")"

echo "--- output restarts the idle limit"
# The watcher of manage.sh with a check of our own instead of its clock: each
# mark is a new number; the check never says the time has come, records what it
# was asked about and lets the child end once it saw a mark newer than the
# child's first line.
mkfifo "$FIX/go"
rc=0
(
    ITEM_GRACE_S=0
    eval "$(sed -n -e '/^run_watched() {/,/^}/p' -e '/^group_left() {/,/^}/p' "$M")"
    n=0 released=""
    mark_now() { n=$((n + 1)); MARK=$n; }
    time_reached() {
        if [ "$2" = 77 ] && [ "$1" -gt 1 ] && [ -z "$released" ]; then
            released=1; echo "idle since mark $1" > "$FIX/restarted"; echo > "$FIX/go"
        fi
        return 1
    }
    run_watched chatty 77 88 "$FIX/chatty.log" bash -c 'echo tick; read -r _ < "$1"' _ "$FIX/go"
) || rc=$?
[ "$rc" -eq 0 ] && grep -qx 'idle since mark 2' "$FIX/restarted" \
    && pass "a line of output moves the start of the idle limit" || fail "restart: $rc"

echo "--- gate 1: one queue, every failed test in the summary"
export MOCK_unit="alpha bad1" MOCK_pty="p1" MOCK_functional="f1"
rc=0; TUIKIT_TEST_WORKERS=2 MAINLINE_REFS=none "$M" check > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && pass "check fails" || fail "check exit 0"
grep -A1 '^failed tests:' "$FIX/o.log" | grep -q 'FAIL unit bad1 ' && pass "the failed suite heads the summary" \
    || { fail "bad1 not named"; cat "$FIX/o.log" >&2; }
grep -q 'Assertions failed:2' "$FIX/o.log" && pass "the collector is on the output" || fail "output hidden"
! grep -q '^valgrind ' "$FIX/o.log" && pass "no stale result of an earlier verb" || fail "stale valgrind counts shown"

echo "--- an unknown verb exits 2, help exits 0"
rc=0; "$M" nonesuch > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 2 ] && pass "unknown verb: 2" || fail "unknown verb: $rc"
grep -q '^Usage:' "$FIX/o.log" && pass "usage is printed" || fail "no usage"
rc=0; "$M" help > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "help: 0" || fail "help: $rc"
rc=0; "$M" unit > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 2 ] && pass "no second name for test" || fail "'unit' is accepted"

echo "$run checks, $failed failed"
[ "$failed" -eq 0 ]
