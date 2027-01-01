#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-11-10
# Functional test: manage.sh check is QA 1, check-deep is QA 2.
#
# policies/testing-model.md, "QA levels": check never starts valgrind,
# sanitizers or coverage; a diff of non-code paths only skips the suites; any
# other path, a test file included, runs all of QA 1; check-deep runs
# valgrind, the sanitizer build's tests and coverage.
#
# Runs on a git tree holding only manage.sh, with cmake, ctest, lcov,
# valgrind and pkg-config of our own first in PATH, which log their calls.
#
# Usage: qa_levels.sh <source dir> <scratch dir>
set -euo pipefail

SRC="$1"
TMP="$2"
FIX="$TMP/qalevels-$$"
case "$FIX" in
    /*/qalevels-[0-9]*) ;;
    *) echo "FAIL: unsafe fixture path: '$FIX'" >&2; exit 1 ;;
esac

run=0 failed=0
pass() { run=$((run + 1)); echo "  PASS: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }

cleanup() {
    case "$FIX" in
        /*/qalevels-[0-9]*) rm -rf "$FIX" ;;
    esac
}
trap cleanup EXIT

mkdir -p "$FIX/tree" "$FIX/bin"
cp "$SRC/manage.sh" "$FIX/tree/manage.sh"
G=(git -C "$FIX/tree" -c user.name=t -c user.email=t@example.org)
"${G[@]}" init -q -b main
echo "build/" >> "$FIX/tree/.git/info/exclude"
mkdir -p "$FIX/tree/docs" "$FIX/tree/src" "$FIX/tree/tests/unit" "$FIX/tree/man"
# The static source checks: stubs that log their call; a file named
# tests/unit/too_long.flag makes check_license.sh fail, as a finding would.
for s in license headers roles platform private_names waits version; do
    cat > "$FIX/tree/tests/unit/check_$s.sh" <<STUB
#!/usr/bin/env bash
echo "check_$s \$*" >> "$FIX/calls"
[ "$s" != license ] || [ ! -e "$FIX/static.fail" ] || { echo "FAIL: a file is too long" >&2; exit 1; }
STUB
done
echo doc > "$FIX/tree/docs/a.txt"
echo c > "$FIX/tree/src/a.c"
echo m > "$FIX/tree/man/a.3"
"${G[@]}" add .
"${G[@]}" commit -q -m base
"${G[@]}" checkout -q -b work

# Mocks: every call is appended to $FIX/calls.
for t in cmake valgrind lcov genhtml lintian; do
    cat > "$FIX/bin/$t" <<MOCK
#!/usr/bin/env bash
echo "$t \$*" >> "$FIX/calls"
MOCK
done
# The code quality tool: logs its call; MOCK_QUALITY_FAIL makes it find a site.
cat > "$FIX/bin/devboard-cli" <<MOCK
#!/usr/bin/env bash
echo "devboard-cli \$*" >> "$FIX/calls"
MOCK
cat >> "$FIX/bin/devboard-cli" <<'MOCK'
if [ -n "${MOCK_QUALITY_FAIL:-}" ]; then
    echo "FAIL src/a.c:1: [params] the function f has 5 parameters"
    echo "static: 3 checks, 1 failed"
    exit 1
fi
echo "static: 3 checks, 0 failed"
MOCK
# coverage reads the line rate from lcov --summary.
cat >> "$FIX/bin/lcov" <<'MOCK'
case "$1" in --summary) echo "  lines.......: 100.0% (10 of 10 lines)" ;; esac
MOCK
cat > "$FIX/bin/pkg-config" <<'MOCK'
#!/usr/bin/env bash
exit 0
MOCK
cat > "$FIX/bin/ctest" <<MOCK
#!/usr/bin/env bash
FIX="$FIX"
MOCK
cat >> "$FIX/bin/ctest" <<'MOCK'
mode=run label=""
while [ $# -gt 0 ]; do
    case "$1" in
        -N) mode=list ;;
        -L) label="$2"; shift ;;
        --test-dir) shift ;;
    esac
    shift
done
if [ "$mode" = list ]; then
    echo "Test project /mock"
    case "$label" in *unit*) echo "  Test #1: unit.alpha" ;; *pty*) echo "  Test #1: pty.p1" ;; *functional*) echo "  Test #1: functional.f1" ;; esac
    exit 0
fi
echo "ctest run" >> "$FIX/calls"
echo "1: Assertions run:   5"; echo "1: Assertions failed:0"
MOCK
chmod +x "$FIX/bin/"*
export PATH="$FIX/bin:$PATH"
export WORKSPACE_LIBS=system
# This test runs inside check; the switches of the outer run are not ours.
unset QA1_PLAIN SANITIZE CODE_QUALITY_SINCE
M="$FIX/tree/manage.sh"
cd "$FIX/tree"

# The package steps need real tools: they are stubbed in a copy of manage.sh.
for fn in do_package run_lintian run_consumer; do
    sed -i "s#^$fn() {#$fn() { echo \"$fn \$*\" >> \"$FIX/calls\"; return 0; }\n${fn}_real() {#" "$M"
done
bash -n "$M" || { echo "FAIL: the stubbed manage.sh does not parse" >&2; exit 1; }
"${G[@]}" commit -q -am stubs
"${G[@]}" branch -f main HEAD
"${G[@]}" checkout -q -b work2
export MAINLINE_REFS=main

calls() { cat "$FIX/calls" 2>/dev/null || true; }
fresh() { : > "$FIX/calls"; }
# grep on the file, not a pipe: with pipefail a closed pipe fails the check.
has_call() { grep -q -e "$1" "$FIX/calls"; }
export MAINLINE_REFS=main

echo "--- check: a docs-only diff skips the suites"
echo more >> docs/a.txt; echo "# x" > NOTES.md
fresh
rc=0; "$M" check > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "exit 0" || { fail "exit $rc"; cat "$FIX/o.log" >&2; }
grep -q '^no code changed: suites skipped: unit pty functional' "$FIX/o.log" && pass "says so" || fail "no skip line"
! has_call "^devboard-cli" && pass "no code quality check for docs" || fail "code quality ran"
! has_call "ctest run" && pass "no suite ran" || fail "a suite ran"
! grep -q '^step ' "$FIX/o.log" && pass "no step line when nothing runs" || fail "step line for skipped run"
! has_call "do_package" && pass "no package build for docs" || fail "package built"

echo "--- check: a man page also builds and lints the packages"
echo more >> man/a.3
fresh
"$M" check > "$FIX/o.log" 2>&1 && pass "exit 0" || fail "man diff failed"
grep -q '^no code changed' "$FIX/o.log" && pass "still no suites" || fail "suites not skipped"
has_call "do_package" && has_call "run_lintian" && pass "package and lintian ran" || fail "package checks missing"
[ "$(grep '^step ' "$FIX/o.log")" = "step 1/2: package
step 2/2: lintian" ] && pass "skipped suites are not counted in M" || fail "step lines: $(grep '^step ' "$FIX/o.log")"
! has_call "ctest run" && pass "and no suite" || fail "a suite ran"

echo "--- check: a test file runs all of QA 1, no valgrind, no coverage, no sanitizer"
echo t > tests/t.c
fresh
rc=0; "$M" check > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "exit 0" || { fail "exit $rc"; cat "$FIX/o.log" >&2; }
! grep -q '^no code changed' "$FIX/o.log" && pass "not skipped" || fail "skipped"
[ "$(grep '^step ' "$FIX/o.log")" = "step 1/6: unit
step 2/6: pty
step 3/6: functional
step 4/6: package
step 5/6: lintian
step 6/6: consumer" ] && pass "check: step N/M: NAME lines" || fail "step lines: $(grep '^step ' "$FIX/o.log")"
! has_call "^devboard-cli" && ! has_call "^check_" && pass "check runs no static check" || fail "a static check ran in check: $(calls)"
! grep -q 'static' "$FIX/o.log" && pass "no static step line" || fail "static in the check output"
[ "$(grep -c '^ctest run' "$FIX/calls")" -eq 3 ] && pass "unit, pty and functional ran" || fail "ctest runs: $(grep -c '^ctest run' "$FIX/calls")"
has_call "do_package" && has_call "run_lintian" && has_call "run_consumer" && pass "package checks ran" || fail "package checks missing"
! has_call "TUIKIT_TEST_WRAPPER=valgrind" && pass "valgrind never started" || fail "valgrind started"
! has_call "^lcov" && pass "lcov never started" || fail "coverage started"
! has_call 'TUIKIT_ENABLE_ASAN=ON' && has_call 'TUIKIT_ENABLE_ASAN=OFF' && pass "build without sanitizers" || fail "sanitizer build in check"
[ ! -e build/result/valgrind.result ] && [ ! -e build/result/coverage.result ] && pass "no QA 2 result files" || fail "QA 2 result files"

echo "--- check: source and docs together run everything"
"${G[@]}" checkout -q -- . 2>/dev/null || true
fresh
"$M" check > "$FIX/o.log" 2>&1
! grep -q '^no code changed' "$FIX/o.log" && has_call "ctest run" && pass "a code path among docs: all of QA 1" || fail "skipped"

echo "--- check: a failing suite fails check"
cat > "$FIX/bin/ctest.fail" <<'MOCK'
MOCK
rm "$FIX/bin/ctest.fail"
sed -i 's/^echo "1: Assertions run:   5"; echo "1: Assertions failed:0"$/[ -z "${MOCK_FAIL:-}" ] || { echo "1: Assertions run:   5"; echo "1: Assertions failed:2"; exit 8; }\n&/' "$FIX/bin/ctest"
rc=0; MOCK_FAIL=1 "$M" check > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && grep -q 'gate(s) failed' "$FIX/o.log" && pass "non-zero, reported" || fail "failure hidden"

echo "--- check: a code quality finding does not concern check"
fresh
rc=0; MOCK_QUALITY_FAIL=1 "$M" check > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && ! has_call "^devboard-cli" && pass "check does not look" || fail "check ran the tool: exit $rc"

echo "--- static: the verb alone"
fresh
rc=0; "$M" static > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && has_call "^devboard-cli code-quality $FIX/tree\$" && pass "static runs the tool" || fail "static: exit $rc"
rc=0; MOCK_QUALITY_FAIL=1 "$M" static > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && pass "static fails with the tool" || fail "static hid a finding"

echo "--- static: every check runs to its end and every failure is listed"
fresh
rc=0; "$M" static > "$FIX/o.log" 2>&1 || rc=$?
c=0; for s in license headers roles platform private_names waits version; do has_call "^check_$s $FIX/tree " && c=$((c + 1)); done
[ "$rc" -eq 0 ] && [ "$c" -eq 7 ] && pass "static runs the 7 source checks" || fail "static: exit $rc, $c scripts"
grep -q '^static: 8 checks, 0 failed' "$FIX/o.log" && pass "static summary" || fail "no summary"
touch "$FIX/static.fail"
rc=0; MOCK_QUALITY_FAIL=1 "$M" static > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && grep -q '^FAIL static code-quality' "$FIX/o.log" && grep -q '^FAIL static check_license' "$FIX/o.log" &&
    grep -q '^static: 8 checks, 2 failed' "$FIX/o.log" && has_call "^check_version " && pass "both failures listed, the rest ran" || fail "failures: $(cat "$FIX/o.log")"
rm -f "$FIX/static.fail"

echo "--- static: without the tool nothing is skipped"
mkdir -p "$FIX/min"
for t in bash env dirname date git nproc mkdir; do ln -s "$(command -v "$t")" "$FIX/min/$t"; done
rc=0; PATH="$FIX/min" "$M" static > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && grep -q 'devboard-cli is not installed' "$FIX/o.log" && pass "fails and says why" || { fail "exit $rc"; cat "$FIX/o.log" >&2; }

echo "--- check-deep: sanitizer tests, valgrind and coverage"
fresh
rc=0; "$M" check-deep > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -eq 0 ] && pass "exit 0" || { fail "exit $rc"; cat "$FIX/o.log" >&2; }
[ "$(grep '^step ' "$FIX/o.log")" = "step 1/6: code-quality
step 2/6: unit
step 3/6: pty
step 4/6: functional
step 5/6: valgrind
step 6/6: coverage" ] && pass "check-deep: step N/M: NAME lines" || fail "step lines: $(grep '^step ' "$FIX/o.log")"
has_call "^devboard-cli code-quality --gate2 $FIX/tree\$" && pass "first check-deep: full analysis, nothing to compare" || fail "no gate2 call: $(calls)"
green="$("${G[@]}" rev-parse HEAD)"
[ "$(cat build/code-quality.green)" = "$green" ] && pass "a green check-deep is recorded" || fail "no record"
has_call "TUIKIT_TEST_WRAPPER=valgrind" && pass "valgrind started" || fail "no valgrind"
has_call "^lcov" && pass "coverage measured" || fail "no lcov"
has_call 'TUIKIT_ENABLE_ASAN=ON' && pass "sanitizer build" || fail "no sanitizer build"
for v in test pty functional valgrind coverage; do
    [ -f "build/result/$v.result" ] && pass "result file: $v" || fail "no result file: $v"
done
! has_call "do_package" && pass "no package step in QA 2" || fail "package in check-deep"

echo "--- check-deep runs everything even with no changed path"
"${G[@]}" stash -q -u 2>/dev/null || true
fresh
"$M" check-deep > "$FIX/o.log" 2>&1 || true
has_call "TUIKIT_TEST_WRAPPER=valgrind" && pass "check-deep never skips" || fail "check-deep skipped"

echo "--- check-deep compares with the last green one; a red one records nothing"
"${G[@]}" commit -q --allow-empty -m later
fresh
rc=0; MOCK_QUALITY_FAIL=1 "$M" check-deep > "$FIX/o.log" 2>&1 || rc=$?
[ "$rc" -ne 0 ] && grep -q '^code-quality FAIL' "$FIX/o.log" && pass "a grown list fails check-deep" || fail "finding not fatal"
has_call "^devboard-cli code-quality --gate2 --since $green $FIX/tree\$" && pass "since the last green" || fail "calls: $(calls)"
[ "$(cat build/code-quality.green)" = "$green" ] && pass "the record stays" || fail "red run recorded"
fresh
CODE_QUALITY_SINCE=main "$M" check-deep > "$FIX/o.log" 2>&1 || true
has_call "^devboard-cli code-quality --gate2 --since main " && pass "CODE_QUALITY_SINCE overrides" || fail "calls: $(calls)"

echo "$run checks, $failed failed"
[ "$failed" -eq 0 ]
