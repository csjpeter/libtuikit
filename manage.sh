#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-10-03
# Maintenance front end of libtuikit: build, test, check and package.

# Every verb delegates to the real tool -- CMake, CTest, CPack, Valgrind,
# lcov -- and decides nothing their own configuration should decide.  The
# vocabulary is the workspace's: see policies/manage-sh-model.md.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# Every build tree lives under build/, which "clean" removes as a whole and
# which is never committed.  build/ itself is the Release tree; the packages
# of one run, and nothing else, are in build/packages/ as the packaging
# policy asks.
BUILD_DIR="$SCRIPT_DIR/build"
PKG_DIR="$BUILD_DIR/packages"
BUILD_DIR_DEBUG="$BUILD_DIR/_debug"
BUILD_DIR_TEST="$BUILD_DIR/_test"
BUILD_DIR_QA1="$BUILD_DIR/_qa1"
BUILD_DIR_VALGRIND="$BUILD_DIR/_valgrind"
BUILD_DIR_CONSUMER="$BUILD_DIR/_consumer"

# The one variable for the cores (policies/testing-model.md, "Tests run through
# a work queue"): it bounds the workers of the test queue and every build.  A
# build inside a queued item gets its share of it (run_item).  It is
# TUIKIT_TEST_WORKERS, else JOBS from the environment (the share of the cores a
# gate is given), else every core.  Nothing here needs the devboard; it may
# only lower the number.
JOBS="${TUIKIT_TEST_WORKERS:-${JOBS:-$(nproc)}}"
case "$JOBS" in
    ''|*[!0-9]*|0) echo "TUIKIT_TEST_WORKERS is '$JOBS'; it is a positive number" >&2; exit 1 ;;
esac

# QA 1 (check) skips the suites when every path changed against the mainline
# matches one of these shell patterns (policies/testing-model.md, "QA levels").
# The list is this one variable; any other path, a test file included, runs
# all of QA 1.
NON_CODE_PATHS="*.md docs/* man/* LICENSE* COPYING* .gitignore"
# Of the non-code paths, these still make check build and lint the packages.
PACKAGED_NON_CODE_PATHS="man/*"
# The mainline the diff is taken against (the first ref that exists).
MAINLINE_REFS="${MAINLINE_REFS:-origin/main main}"

# How libptytest, the test instrument, is found (policies/dependencies-model.md):
#   bundled  the submodule deps/libptytest, pinned to a release tag, built
#            with the tests and linked statically (the default: this is an
#            open-source project, and a stranger needs nothing of ours)
#   system   the installed libptytest0.1-dev package, linked dynamically
#   auto     the package when it is installed, else the submodule
WORKSPACE_LIBS="${WORKSPACE_LIBS:-bundled}"
case "$WORKSPACE_LIBS" in
    bundled|system|auto) ;;
    *) echo "WORKSPACE_LIBS is '$WORKSPACE_LIBS'; it is bundled, system or auto" >&2; exit 1 ;;
esac

usage() {
    cat <<'USAGE'
Usage: ./manage.sh <command> [args]

Commands:
  deps                  Install build and test dependencies (apt or dnf; needs root);
                        includes test-base
  test-base             Create or refresh the test base containers in /var/lib/lxc-bases
                        (this project has none: says so, exits 0)
  build                 Release build (build/)
  debug                 Debug build with ASAN + UBSan (build/_debug)
  test [NAME...]        Unit tests, ASAN + UBSan -- the command run most often
  pty [NAME...]         PTY tests: real programs through a real PTY, ASAN + UBSan
  functional [NAME...]  Functional tests: manage.sh and the capabilities
                        (test, pty and functional take --list: every name)
  coverage              Line coverage of the library: every suite once, the raw counters
                        per kind in build/coverage/{unit,functional,pty}, per-file
                        figures; no threshold, fails only when a suite fails
  valgrind              Every unit suite under Valgrind on a clean Release build
  static                Every static check, each to its end: the code measures
                        (devboard-cli code-quality, a ratchet against code-quality.allow,
                        docs/code-quality.md) and the source checks tests/unit/check_{license,
                        headers,roles,platform,private_names,waits,version}.sh
  consumer              Build and run the example against the built .deb packages
  check                 QA 1: unit, pty, functional, package, lintian, consumer; no static check (no
                        valgrind, sanitizer or coverage); skips the suites when only
                        non-code paths changed against the mainline
  check-deep            QA 2: the full code quality analysis, sanitizer-build tests (unit,
                        pty, functional), valgrind and coverage, one after the other;
                        results in build/result/
  package [deb|rpm|all] Build the packages with CPack into build/packages/ (libtuikit0.3,
                        libtuikit0.3-dev), lintian-checked; empty on failure; never tags or pushes
  tag-build VERSION     Make the annotated tag vVERSION on HEAD, locally; pushes nothing
  timing [KEY-N]        Print the gate line "Gate 1 (PROJECT, KEY-N): <total>s (...)" from
                        build/timing.log; with a ticket key, comment that line on the
                        ticket (issue-cli); with no key the ", KEY-N" part is left out
  clean                 Remove build/
  help                  This message

test, pty, functional, valgrind and coverage write build/result/<verb>.result
(policies/manage-sh-model.md); an unknown command exits 2.  check is QA 1 and
check-deep is QA 2 (policies/testing-model.md, "QA levels").

libptytest, the test instrument, comes as the submodule deps/libptytest
(WORKSPACE_LIBS=bundled, the default; deps and the test builds initialise it
and check that its pin is a release tag) or as the installed libptytest0.1-dev
(WORKSPACE_LIBS=system); WORKSPACE_LIBS=auto takes the package when present.

Every test step (test, pty, functional, and the suites of valgrind and coverage) runs
its suites through a work queue; check runs unit, pty and functional through one
queue, with package, lintian and consumer in a lane beside it.  TUIKIT_TEST_WORKERS
(default: JOBS, else every core) bounds the workers and every build.  Each worker takes one
suite, writes its output into its own file and appends it, whole, to
build/_logs/collect-*.log under a lock; the result is the one of a serial run
(TUIKIT_TEST_WORKERS=1).  Nothing here needs the devboard.

Every item is watched for silence: one that prints nothing for ITEM_IDLE_S
seconds (330, above the hang limit of one test) is killed, with a line that
names it and the limit.

One suite, or one test of a suite (NAME: a suite, SUITE:TEST, a test, or a glob):
  ./manage.sh test test-decoder
  ./manage.sh test 'test-decoder:test_paste*'
  ./manage.sh test --list
A named run writes the result file only when it ran the whole kind; an unknown
name exits 2.
USAGE
}

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------

# libptytest, the PTY test instrument, is not in these lists: in the bundled
# way it is the submodule, and in the system way libptytest0.1-dev comes from the
# workspace's own apt repository (added below).
APT_DEPS="build-essential cmake pkg-config git valgrind lcov lintian dpkg-dev
          rpm file locales groff"
DNF_DEPS="gcc make cmake pkgconf-pkg-config git valgrind lcov rpm-build
          dpkg glibc-langpack-en groff"

# libs_mode: the way libptytest is found, "auto" resolved: bundled or system.
libs_mode() {
    if [ "$WORKSPACE_LIBS" = auto ]; then
        if pkg-config --exists ptytest-0.1; then echo system; else echo bundled; fi
    else
        echo "$WORKSPACE_LIBS"
    fi
}

# ensure_libs: libptytest is there in the chosen way, or this says what to do.
# Bundled: the submodule is initialised when it is missing or not at the
# commit the superproject pins, and the pin must be a release tag.
ensure_libs() {
    local mode sub="$SCRIPT_DIR/deps/libptytest" status tag
    mode="$(libs_mode)"
    if [ "$mode" = system ]; then
        if ! pkg-config --exists ptytest-0.1; then
            echo "libptytest: WORKSPACE_LIBS=system, but libptytest0.1-dev is not installed." >&2
            echo "  Install it (./manage.sh deps with WORKSPACE_LIBS=system)," >&2
            echo "  or use the bundled submodule: WORKSPACE_LIBS=bundled." >&2
            return 1
        fi
        return 0
    fi
    status="$(git -C "$SCRIPT_DIR" submodule status -- deps/libptytest 2>&1)" || {
        echo "libptytest: cannot read the submodule state: $status" >&2
        echo "  This is not a git checkout, or deps/libptytest is not in .gitmodules." >&2
        echo "  Put libptytest at deps/libptytest, or use WORKSPACE_LIBS=system." >&2
        return 1
    }
    case "$status" in
        ''|[-+U]*)
            echo "libptytest: initialising the submodule deps/libptytest"
            git -C "$SCRIPT_DIR" submodule update --init --recursive -- deps/libptytest || {
                echo "libptytest: git submodule update failed (no network? no .gitmodules entry?)." >&2
                echo "  Use WORKSPACE_LIBS=system with libptytest0.1-dev installed instead." >&2
                return 1
            }
            ;;
    esac
    tag="$(git -C "$sub" describe --tags --exact-match HEAD)" || {
        echo "libptytest: the commit deps/libptytest is pinned to is not a release tag." >&2
        echo "  Pin it to a vX.Y.Z tag of libptytest (policies/dependencies-model.md)." >&2
        return 1
    }
    case "$tag" in
        v[0-9]*.[0-9]*.[0-9]*) ;;
        *) echo "libptytest: '$tag' is not a release tag (vX.Y.Z)." >&2; return 1 ;;
    esac
}

# The project's test base containers (policies/agent-container-model.md, 4a).
# libtuikit's tests need none: say so and succeed.  Idempotent.
test_base() {
    echo "test-base: libtuikit has no test base container; nothing to do."
}

install_deps() {
    local apt_deps="$APT_DEPS" dnf_deps="$DNF_DEPS"
    if [ "$(libs_mode)" = system ]; then
        apt_deps="$apt_deps libptytest0.1-dev"
        dnf_deps="$dnf_deps libptytest0.1-devel"
    fi
    if command -v apt-get >/dev/null; then
        # shellcheck disable=SC2086
        apt-get update && apt-get install -y $apt_deps
    elif command -v dnf >/dev/null; then
        # shellcheck disable=SC2086
        dnf install -y $dnf_deps
    else
        echo "deps: no apt-get or dnf; install by hand:" >&2
        echo "  a C11 compiler, cmake >= 3.20, pkg-config, git, valgrind, lcov," >&2
        echo "  lintian, dpkg-deb, rpmbuild, groff" >&2
        return 1
    fi
    # The submodule needs git and network, not root: it is part of deps too.
    if [ "$(libs_mode)" = bundled ]; then
        ensure_libs
    fi
    test_base
}

# ---------------------------------------------------------------------------
# Builds
#
# -DENABLE_COVERAGE is passed explicitly on every configure: coverage
# instrumentation is sticky in a CMake cache and would otherwise leak into
# release binaries and packages (policies/testing-model.md).
# ---------------------------------------------------------------------------

build_release() {
    cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release \
          -DCMAKE_INSTALL_PREFIX=/usr \
          -DENABLE_COVERAGE=OFF -DTUIKIT_ENABLE_ASAN=OFF \
          -DTUIKIT_BUILD_TESTS=OFF -DTUIKIT_TEST_WRAPPER=
    cmake --build "$BUILD_DIR" --parallel "$JOBS"
    echo "Release build done: $BUILD_DIR"
}

# build_debug_into <dir> [<test bin root>]
# Each step is chained: a failure is the function's status, also where a
# caller has switched "set -e" off (an "if" or "||" list).
build_debug_into() {
    local dir="$1" bin_root="${2:-$1/tests}"
    ensure_libs &&
    cmake -S "$SCRIPT_DIR" -B "$dir" -DCMAKE_BUILD_TYPE=Debug \
          -DENABLE_COVERAGE=OFF "-DTUIKIT_ENABLE_ASAN=${SANITIZE:-ON}" \
          -DTUIKIT_BUILD_TESTS=ON -DTUIKIT_TEST_WRAPPER= \
          "-DWORKSPACE_LIBS=$(libs_mode)" \
          "-DTUIKIT_TEST_BIN_ROOT=$bin_root" &&
    cmake --build "$dir" --parallel "$JOBS"
}

build_debug() {
    build_debug_into "$BUILD_DIR_DEBUG"
    echo "Debug build done: $BUILD_DIR_DEBUG"
}

# ---------------------------------------------------------------------------
# The result file (policies/manage-sh-model.md, "The integrator reads the
# output").  test, functional, pty, integration, valgrind and coverage write
# build/result/<verb>.result: deleted at the start, "running" while the
# suites run, final on every exit path (res_end, and the EXIT trap of
# "timed" for a path that did not get there).
# ---------------------------------------------------------------------------

RES_DIR="$BUILD_DIR/result"
RES_VERB=""
RES_START=0
RES_STARTED=""
RES_SCOPES=()
RES_SUITES=()
# Every failed test of the run, one line each (failed_tests).
FAILED_LIST="$BUILD_DIR/_logs/failed-tests.txt"
FAILED_ALL="$BUILD_DIR/_logs/failed-gates.txt"

# short_commit: the short id of HEAD, with + after it for a dirty tree.
short_commit() {
    local commit dirty=""
    commit="$(git -C "$SCRIPT_DIR" rev-parse --short HEAD)" || commit=unknown
    if [ "$commit" != unknown ] &&
       [ -n "$(git -C "$SCRIPT_DIR" status --porcelain)" ]; then
        dirty="+"
    fi
    printf '%s%s' "$commit" "$dirty"
}

res_begin() {
    RES_VERB="$1"
    RES_START="$(date +%s)"
    RES_STARTED="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    RES_SCOPES=()
    RES_SUITES=()
    mkdir -p "$RES_DIR"
    rm -f "$RES_DIR/$RES_VERB.result"
    res_write running 0
}

# res_write <status> <exit>: the file as it is now, replaced in one step.
res_write() {
    local status="$1" code="$2" line a=0 f=0 n=0 file="$RES_DIR/$RES_VERB.result"
    for line in "${RES_SUITES[@]}"; do
        set -- $line
        n=$((n + 1)); a=$((a + $3)); f=$((f + $4))
    done
    {
        echo "format: manage-result/1"
        echo "verb: $RES_VERB"
        echo "commit: $(short_commit)"
        echo "started: $RES_STARTED"
        echo "seconds: $(( $(date +%s) - RES_START ))"
        echo "exit: $code"
        echo "status: $status"
        echo "suites: $n"
        echo "assertions: $a"
        echo "failed: $f"
        for line in "${RES_SCOPES[@]}"; do echo "scope: $line"; done
        for line in "${RES_SUITES[@]}"; do echo "suite: $line"; done
    } > "$file.new"
    mv "$file.new" "$file"
}

# res_end <exit>: the final file.  pass = exit 0; fail = suites ran and the
# verb failed (a suite); error = the verb could not run them.
res_end() {
    local code="$1" status=pass line
    [ -n "$RES_VERB" ] || return 0
    if [ "$code" -ne 0 ]; then
        status=error
        [ "${#RES_SUITES[@]}" -eq 0 ] || status=fail
    fi
    res_write "$status" "$code"
    RES_VERB=""
}

# parse_counts <log> <exit>: P_A assertions and P_F failed, as the suite's
# own runner counted.  The runners differ (libptytest's "Assertions run:",
# the checking scripts' "checked: N, failed: M" or "N checks, M failed");
# a suite that prints none counts as one assertion, its own exit status.
parse_counts() {
    local log="$1" code="$2" s
    P_A=""; P_F=""
    if grep -q 'Assertions run: *[0-9]' "$log"; then
        P_A="$(sed -n 's/.*Assertions run: *\([0-9][0-9]*\).*/\1/p' "$log" | awk '{ s += $1 } END { print s }')"
        P_F="$(sed -n 's/.*Assertions failed: *\([0-9][0-9]*\).*/\1/p' "$log" | awk '{ s += $1 } END { print s + 0 }')"
    elif s="$(grep -Eo 'checked: [0-9]+, failed: [0-9]+' "$log" | tail -n 1)" && [ -n "$s" ]; then
        P_A="$(sed 's/checked: \([0-9]*\),.*/\1/' <<< "$s")"
        P_F="$(sed 's/.*failed: //' <<< "$s")"
    elif s="$(grep -Eo '[0-9]+ checks, [0-9]+ failed' "$log" | tail -n 1)" && [ -n "$s" ]; then
        P_A="$(sed 's/ checks.*//' <<< "$s")"
        P_F="$(sed 's/.*checks, \([0-9]*\) failed/\1/' <<< "$s")"
    elif s="$(grep -Eo '[0-9]+ checks over' "$log" | tail -n 1)" && [ -n "$s" ]; then
        P_A="${s%% *}"; P_F=0
    else
        P_A=1; P_F=0
        [ "$code" -eq 0 ] || P_F=1
    fi
}

# Workers of the test queue: the one variable for the cores.
TEST_WORKERS="$JOBS"
export BUILD_DIR

# Items that take the longest are queued first, so that a slow one does not
# start last and hold the end of the run.  The rest keep ctest's order.
QUEUE_FIRST="workspace-libs package-output package-tag package-refused qa-levels test-base result timing"

# suite_log <prefix> <test name>: the own file of the suite's output.
suite_log() {
    local log="$BUILD_DIR/_logs/suite-$1$2.log"
    echo "${log//\/\//\/}"
}

# A child process is waited for by silence, not by the clock
# (policies/testing-model.md): every byte restarts the idle limit.  The limits
# only recognise a hang (test-strategies-model.md): the idle limit stands above
# the 300 s hang limit of one test, which names what it waited for, and the
# ceiling above the largest ctest TIMEOUT.  After the child is gone, or after a
# TERM, what is left gets the grace and then KILL.  Each is a setting.
ITEM_IDLE_S=${ITEM_IDLE_S:-330}
ITEM_CEILING_S=${ITEM_CEILING_S:-1000}
ITEM_GRACE_S=${ITEM_GRACE_S:-2}

# mark_now: the moment now, in MARK.  time_reached <mark> <seconds>: has that
# long passed since it?  The one check of a time of the watcher.
mark_now() { MARK=$SECONDS; }
time_reached() { [ $(( SECONDS - $1 )) -ge "$2" ]; }

# group_left <pgid>: gives the group the grace to end, then kills it.
group_left() {
    local t0
    mark_now; t0=$MARK
    while kill -0 -- "-$1" 2>/dev/null && ! time_reached "$t0" "$ITEM_GRACE_S"; do sleep 0.1; done
    if kill -0 -- "-$1" 2>/dev/null; then kill -KILL -- "-$1"; fi
}

# run_watched <name> <idle s> <ceiling s> <log> <command...>
# The command in a session of its own, its output in <log>.  Its exit status;
# 124 when it was killed for silence or at the ceiling, which the log says.
# env: a background command of a script would ignore SIGINT and SIGQUIT.
run_watched() {
    local name="$1" idle="$2" ceiling="$3" log="$4" pid size seen=0 t0 last why="" rc=0
    shift 4
    mark_now; t0=$MARK last=$MARK
    : > "$log"
    setsid env --default-signal=INT,QUIT "$@" >> "$log" 2>&1 &
    pid=$!
    trap 'kill -TERM -- "-$pid"; exit 130' INT TERM
    while kill -0 "$pid" 2>/dev/null; do
        sleep 0.2
        size="$(wc -c < "$log")"
        if [ "$size" != "$seen" ]; then seen="$size"; mark_now; last=$MARK; fi
        if time_reached "$last" "$idle"; then
            why="printed nothing for $idle s (idle limit)"
        elif time_reached "$t0" "$ceiling"; then
            why="still runs after $ceiling s (ceiling)"
        else
            continue
        fi
        # It may have ended since the check above: then nothing is killed.
        kill -TERM -- "-$pid" 2>/dev/null || why=""
        break
    done
    [ -z "$why" ] || group_left "$pid"
    wait "$pid" || rc=$?
    if [ -n "$why" ]; then
        echo "FAIL: ***Timeout: $name $why; killed" >> "$log"
        rc=124
    elif kill -0 -- "-$pid" 2>/dev/null; then
        echo "note: $name ended and left processes behind; not waited for" | tee -a "$log" >&2
        group_left "$pid"
    fi
    trap - INT TERM
    return "$rc"
}

# run_item <item dir> <build dir> <prefix> <test name>
# One item of the queue, run by a worker: ctest on the one test, its whole
# output in the worker's own file <log>, then the file is appended to the
# collecting log and shown, as one piece, under a lock.  The exit status of
# ctest and the seconds go to <log>.rec; the verdict is read from there.
# A build inside the item uses the item's share of the cores (ITEM_JOBS); a
# named run hands the chosen tests of a suite over in <item dir>/only.<name>.
run_item() {
    local idir="$1" dir="$2" prefix="$3" name="$4" log t0 crc=0 only=""
    log="$(suite_log "$prefix" "$name")"
    t0="$(date +%s)"
    mkdir -p "$(dirname "$log")"
    [ ! -f "$idir/only.$name" ] || only="$(< "$idir/only.$name")"
    TUIKIT_TEST_ONLY="$only" TUIKIT_TEST_WORKERS="$ITEM_JOBS" CMAKE_BUILD_PARALLEL_LEVEL="$ITEM_JOBS" \
        run_watched "$name" "$ITEM_IDLE_S" "$ITEM_CEILING_S" "$log" \
        ctest --test-dir "$dir" -R "^${name//./\\.}\$" -V --no-tests=error || crc=$?
    echo "$crc $(( $(date +%s) - t0 ))" > "$log.rec"
    flock "$idir/lock" sh -c 'cat "$1" >> "$2"; cat "$1"' _ "$log" "$idir/collect.log"
}
export -f run_item suite_log group_left run_watched mark_now time_reached
export ITEM_IDLE_S ITEM_CEILING_S ITEM_GRACE_S

# list_names <build dir> <label regex>: the tests of the label, one per line.
list_names() {
    ctest --test-dir "$1" -N -L "$2" | sed -n 's/^ *Test *#[0-9]*: //p'
}

# queue_new: a fresh item directory of the queue, in IDIR.
queue_new() {
    mkdir -p "$BUILD_DIR/_logs"
    IDIR="$(mktemp -d "$BUILD_DIR/_logs/queue-XXXXXX")"
    : > "$IDIR/lock"
    : > "$IDIR/collect.log"
}

# queue_run <prefix> <build dir> <collect log name> <test name>...
# The one queue: TEST_WORKERS workers take one name each, the longest items
# first, until the list is empty.  Uses and removes the directory in IDIR.
queue_run() {
    local prefix="$1" dir="$2" collect="$3" ordered="" first="" rest="" name log rc=0
    shift 3
    for name in "$@"; do
        log="$(suite_log "$prefix" "$name")"
        rm -f "${log:?}.rec"
        case " $QUEUE_FIRST " in
            *" ${name#*.} "*) first="$first$name"$'\n' ;;
            *) rest="$rest$name"$'\n' ;;
        esac
    done
    ordered="$first$rest"
    ITEM_JOBS=$(( JOBS / TEST_WORKERS ))
    [ "$ITEM_JOBS" -ge 1 ] || ITEM_JOBS=1
    export ITEM_JOBS
    printf '%s' "$ordered" | xargs -r -d '\n' -P "$TEST_WORKERS" -I{} \
        bash -c 'run_item "$@"' _ "$IDIR" "$dir" "$prefix" {} || {
        echo "the test queue itself failed" >&2
        rc=1
    }
    # The collecting log: every item whole, in the order the workers ended.
    cp "$IDIR/collect.log" "$BUILD_DIR/_logs/collect-$collect.log"
    for name in "$@"; do rm -f "${IDIR:?}/only.${name:?}"; done
    rm -f "${IDIR:?}/lock" "${IDIR:?}/collect.log"
    rmdir "$IDIR"
    return "$rc"
}

# failed_tests <step> <suite> <status> <log>: one line per failed test of the
# suite -- step, suite, test name, a one-line cause and the log position.
failed_tests() {
    awk -v step="$1" -v suite="$2" -v st="$3" -v log_="$4" '
        function out(test, cause, line) {
            printf "FAIL %s %s %s: %s (%s:%d)\n", step, suite, test, substr(cause, 1, 160), log_, line
            n++
        }
        { sub(/^[0-9]+: /, "") }
        /^ +[A-Za-z0-9_]+ FAIL$/ {
            out($1, cause == "" ? st : cause, causeline ? causeline : NR); cause = ""; causeline = 0; loose = 0; next
        }
        /FAIL/ && !/Assertions failed|checks, |checked: / {
            text_ = $0; sub(/^ +/, "", text_)
            if (cause == "") { cause = text_; causeline = NR }
            if (text_ ~ /^FAIL: /) { sub(/^FAIL: /, "", text_); text[++loose] = text_; at[loose] = NR }
        }
        END {
            for (i = 1; i <= loose; i++) out("-", text[i], at[i])
            if (!n) out("-", cause == "" ? st : cause, causeline ? causeline : NR)
        }' "$4"
}

# record_suites <step> <prefix> <test name>...: adds the verdict of every item
# to the result, in the order given, and every failed test to the list of the
# run.  Non-zero when any failed.
record_suites() {
    local step="$1" prefix="$2" name log st rc=0 crc secs
    shift 2
    for name in "$@"; do
        log="$(suite_log "$prefix" "$name")"
        if [ ! -f "$log.rec" ]; then
            echo "no result of item $name" >&2
            RES_SUITES+=("$prefix${name#*.} fail 0 1 0")
            echo "FAIL $step $prefix${name#*.} -: no result ($log:0)" >> "$FAILED_LIST"
            rc=1
            continue
        fi
        read -r crc secs < "$log.rec"
        parse_counts "$log" "$crc"
        if [ "$crc" -eq 0 ] && [ "$P_F" -eq 0 ]; then
            st=pass
        else
            rc=1
            if grep -q '\*\*\*Timeout' "$log"; then st=timeout; P_A=0; P_F=0
            elif grep -Eq 'SEGFAULT|Subprocess aborted|\*\*\*Exception' "$log"; then st=crash; P_A=0; P_F=0
            else
                st=fail
                [ "$P_F" -gt 0 ] || P_F=1
            fi
            failed_tests "$step" "$prefix${name#*.}" "$st" "$log" >> "$FAILED_LIST"
        fi
        RES_SUITES+=("$prefix${name#*.} $st $P_A $P_F $secs")
    done
    return "$rc"
}

# run_suites <prefix> <build dir> <label regex>
# Runs every suite of the label through one queue (an item is one suite), and
# records it in the result in the order of ctest's list, so that the result is
# the one of a serial run.  A failed suite does not stop the others; the status
# is non-zero when any failed.
run_suites() {
    local prefix="$1" dir="$2" label="$3" names rc=0
    names="$(list_names "$dir" "$label")" || return 1
    if [ -z "$names" ]; then
        echo "no tests found for label $label in $dir" >&2
        return 1
    fi
    queue_new
    # shellcheck disable=SC2086
    queue_run "$prefix" "$dir" "${prefix//\//-}${label//[^a-z]/}" $names || rc=1
    # shellcheck disable=SC2086
    record_suites "$RES_VERB" "$prefix" $names || rc=1
    return "$rc"
}

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

# test_tree: the tree and the sanitizer switch of this run, in TREE and SAN.
# QA 1 (check) runs the suites on a build without sanitizers.
test_tree() {
    TREE="$BUILD_DIR_TEST"; SAN=ON
    if [ -n "${QA1_PLAIN:-}" ]; then TREE="$BUILD_DIR_QA1"; SAN=OFF; fi
}

# The test tree builds the tests where the integrator runs them from:
# build/tests/<category>/bin/<name>.
build_tests() {
    SANITIZE="$SAN" build_debug_into "$TREE" "$BUILD_DIR/tests" || return 1
    # Evidence of an earlier run would be taken for this run's.
    if [ -d "$TREE/evidence" ]; then
        ( cd "$TREE" && rm -rf evidence )
    fi
}

# with_test_env <command...>: halt_on_error makes a sanitiser finding fail the
# suite instead of being printed and forgotten.  A failed screen assertion
# leaves its evidence (report, screen, screen with colours) under the tree.
with_test_env() {
    PTYTEST_EVIDENCE_DIR="$TREE/evidence" \
    ASAN_OPTIONS="halt_on_error=1:detect_leaks=1" \
    UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" \
        "$@"
}

# declared_suites <kind>: "<suite> <source file>" for every project_test() line
# of tests/CMakeLists.txt of that kind (the source is empty for a script).  The
# declarations are read, nothing is configured or built.
declared_suites() {
    sed -En -e "s/^project_test\\($1 +([^ ]+) +SOURCES +([^ )]+).*/\\1 \\2/p" \
        -e "s/^project_test\\($1 +([^ ]+) +SCRIPT .*/\\1/p" \
        "$SCRIPT_DIR/tests/CMakeLists.txt"
}

# suite_tests <kind> <suite>: the test names a suite registers (its TEST_CASE
# entries, read from the source); a script suite and the capability programs
# have none.
suite_tests() {
    local src
    case "$2" in cap-*) return 0 ;; esac
    src="$(declared_suites "$1" | sed -n "s/^$2 //p")"
    [ -n "$src" ] || return 0
    # grep exits 1 for a source with no case: no names, not an error
    { grep -o 'TEST_CASE([A-Za-z0-9_]*)' "$SCRIPT_DIR/tests/$src" || [ $? -eq 1 ]; } |
        sed 's/^TEST_CASE(\(.*\))$/\1/'
}

# all_names <kind> <test name>...: every name a NAME argument can match, as
# "<suite>" and "<suite>:<test>" lines.
all_names() {
    local kind="$1" name t tests
    shift
    for name in "$@"; do
        echo "${name#*.}"
        tests="$(suite_tests "$kind" "${name#*.}")" || return 1
        for t in $tests; do echo "${name#*.}:$t"; done
    done
}

# run_named <verb> <label> <NAME>...: the tests the names choose, through the
# same queue and output.  Writes the result file only when that is the whole
# kind.  An unknown name: the names, and status 2.
run_named() {
    local verb="$1" label="$2" names all n want hit rc=0 suite complete=1
    local passed=0 bad=0 line st
    local -A whole=() part=()
    local chosen=()
    shift 2
    names="$(list_names "$TREE" "^${label}\$")" || return 1
    [ -n "$names" ] || { echo "no tests found for label $label in $TREE" >&2; return 1; }
    # shellcheck disable=SC2086
    all="$(all_names "$label" $names)" || return 1
    for want in "$@"; do
        hit=0
        while IFS= read -r n; do
            case "$n" in
                *:*)
                    # shellcheck disable=SC2254
                    case "$n" in
                        $want) hit=1; part[${n%%:*}]+=" ${n#*:}" ;;
                        *) case "${n#*:}" in $want) hit=1; part[${n%%:*}]+=" ${n#*:}" ;; esac ;;
                    esac ;;
                *)
                    # shellcheck disable=SC2254
                    case "$n" in $want) hit=1; whole[$n]=1 ;; esac ;;
            esac
        done <<< "$all"
        if [ "$hit" -eq 0 ]; then
            { echo "unknown test name '$want'; the names are:"; echo "$all"; } >&2
            return 2
        fi
    done
    for n in $names; do
        suite="${n#*.}"
        if [ -n "${whole[$suite]:-}" ]; then chosen+=("$n")
        elif [ -n "${part[$suite]:-}" ]; then chosen+=("$n"); complete=0
        else complete=0
        fi
    done
    if [ "$complete" -eq 1 ]; then res_begin "$verb"; else RES_SUITES=(); fi
    queue_new
    for n in "${chosen[@]}"; do
        suite="${n#*.}"
        [ -n "${whole[$suite]:-}" ] || echo "${part[$suite]# }" > "$IDIR/only.$n"
    done
    with_test_env queue_run "" "$TREE" "named-$label" "${chosen[@]}" || rc=1
    record_suites "$verb" "" "${chosen[@]}" || rc=1
    for line in "${RES_SUITES[@]}"; do
        read -r _ st _ <<< "$line"
        if [ "$st" = pass ]; then passed=$((passed + 1)); else bad=$((bad + 1)); fi
    done
    [ "$complete" -eq 0 ] || res_end "$rc"
    cat "$FAILED_LIST"
    echo "named run: $passed passed, $bad failed"
    return "$rc"
}

# run_label <verb> <label> [--list | NAME...]
run_label() {
    local verb="$1" label="$2" rc=0 names
    shift 2
    test_tree
    if [ "${1:-}" = --list ]; then
        # Builds nothing: the names come from the test sources.
        names="$(declared_suites "$label" | cut -d' ' -f1 | sed "s/^/$label./")" || return 1
        # shellcheck disable=SC2086
        all_names "$label" $names
        return
    fi
    mkdir -p "$BUILD_DIR/_logs"
    : > "$FAILED_LIST"
    if [ "$#" -gt 0 ]; then
        build_tests || return 1
        run_named "$verb" "$label" "$@"
        return
    fi
    res_begin "$verb"
    if ! build_tests; then
        res_end 1
        return 1
    fi
    with_test_env run_suites "" "$TREE" "^${label}\$" || rc=1
    if [ -d "$TREE/evidence" ]; then
        echo "Evidence of failed assertions: $TREE/evidence"
    fi
    res_end "$rc"
    return "$rc"
}

run_unit() { run_label test unit "$@"; }
run_pty()  { run_label pty pty "$@"; }
run_functional() { run_label functional functional "$@"; }

# valgrind runs every unit suite (and only those: pty and functional have
# verbs of their own) on a clean Release build.
run_valgrind() {
    local rc=0
    res_begin valgrind
    if ! command -v valgrind >/dev/null; then
        echo "valgrind is not installed; install it with: ./manage.sh deps" >&2
        res_end 1
        return 1
    fi
    # A clean Release build: sanitiser and coverage instrumentation both
    # interfere with Valgrind's own.  Children of the tests (the fixture,
    # cat, sh) are not traced: the library is what is under examination.
    if ! { ensure_libs &&
           cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR_VALGRIND" -DCMAKE_BUILD_TYPE=Release \
              -DENABLE_COVERAGE=OFF -DTUIKIT_ENABLE_ASAN=OFF -DTUIKIT_BUILD_TESTS=ON \
              "-DWORKSPACE_LIBS=$(libs_mode)" \
              "-DTUIKIT_TEST_WRAPPER=valgrind;--error-exitcode=1;--leak-check=full;--errors-for-leak-kinds=definite;--track-fds=no;--quiet" &&
           cmake --build "$BUILD_DIR_VALGRIND" --parallel "$JOBS"; }; then
        res_end 1
        return 1
    fi
    # Valgrind does not emulate SIGTSTP stops (measured); the one test that
    # needs a real stop says so and is checked by the other runs.
    # Valgrind makes a single test many times slower: a longer silence.
    TUIKIT_TEST_UNDER_VALGRIND=1 run_suites "" "$BUILD_DIR_VALGRIND" '^unit$' || rc=1
    res_end "$rc"
    return "$rc"
}

# Coverage (policies/manage-sh-model.md, "Coverage: the raw data the integrator
# reads").  One instrumented build tree, build/_coverage, holds the .gcno;
# every suite runs once, and the .gcda of each kind go into build/coverage/KIND
# (GCOV_PREFIX), so nothing is shared or zeroed between the kinds.  No threshold
# is here: the integrator computes the figures and the unions from the raw
# counters and judges them.  What is printed and in the result file is
# informational.  The build tree is outside build/coverage on purpose.
COV_KINDS="unit functional pty"

cov_build() {
    cmake -S "$SCRIPT_DIR" -B "$1" -DCMAKE_BUILD_TYPE=Debug \
          -DENABLE_COVERAGE=ON -DTUIKIT_ENABLE_ASAN=OFF -DTUIKIT_BUILD_TESTS=ON \
          "-DWORKSPACE_LIBS=$(libs_mode)" \
          -DTUIKIT_TEST_WRAPPER= &&
    cmake --build "$1" --parallel "$JOBS"
}

# cov_run <kind> <build dir>: the suites of one kind, their counters under
# build/coverage/<kind>.  A program started with a cleared environment wrote its
# counters beside the objects, during this kind: they are moved to its
# directory (_stray/).  Non-zero when a suite failed.
cov_run() {
    local kind="$1" dir="$2" out="$BUILD_DIR/coverage/$1" rc=0 f to
    mkdir -p "$out"
    GCOV_PREFIX="$out" GCOV_PREFIX_STRIP=0 run_suites "$kind/" "$dir" "^$kind\$" || rc=1
    while IFS= read -r f; do
        to="$out/_stray/${f#/}"
        mkdir -p "$(dirname "$to")" && mv "$f" "$to" || rc=1
    done < <(find "$dir" -name '*.gcda')
    return "$rc"
}

# cov_extract <captured> <tracefile>: the capture cut to the product code.
cov_extract() {
    lcov --extract "$1" "$SCRIPT_DIR/src/*" --output-file "$2"
}

# cov_report <kind> <build dir> <work dir>: the per-file figures of one kind,
# for the developer, and its scope line.  lcov wants each .gcda beside its
# .gcno, so the pairs are put together in <work dir>/<kind>; the baseline
# (<work dir>/base.info) brings in the lines no suite of the kind reached.
cov_report() {
    local kind="$1" dir="$2" work="$3" data="$BUILD_DIR/coverage/$1"
    local f rel obj pairs=0 info lines pct
    local add=(--add-tracefile "$3/base.info")
    info="$work/$kind.info"
    while IFS= read -r f; do
        rel="${f#"$data"/}"
        obj="${rel#_stray/}"
        obj="/${obj%.gcda}"
        mkdir -p "$(dirname "$work/$kind/${rel%.gcda}")" &&
        cp "$obj.gcno" "$work/$kind/${rel%.gcda}.gcno" &&
        cp "$f" "$work/$kind/$rel" || return 1
        pairs=$((pairs + 1))
    done < <(find "$data" -name '*.gcda')
    if [ "$pairs" -gt 0 ]; then
        lcov --capture --directory "$work/$kind" --output-file "$info.all" &&
        cov_extract "$info.all" "$info.run" || return 1
        add+=(--add-tracefile "$info.run")
    else
        echo "coverage: the $kind suites left no counters"
    fi
    lcov "${add[@]}" --output-file "$info" || return 1
    echo "== per-file line coverage: $kind =="
    lcov --list "$info" || return 1
    lines="$(lcov --summary "$info" | sed -n 's/.*(\([0-9][0-9]*\) of \([0-9][0-9]*\) lines).*/\1 \2/p')"
    pct="$(lcov --summary "$info" | awk '/lines\.*:/ { sub("%", "", $2); print $2 }')"
    if [ -z "$lines" ] || [ -z "$pct" ]; then
        echo "coverage: could not read the line rate of $kind from lcov --summary" >&2
        return 1
    fi
    echo "Line coverage of src/, $kind: $pct%"
    RES_SCOPES+=("$kind build/coverage/$kind $lines")
}

run_coverage() {
    local rc=0 kind dir="$BUILD_DIR/_coverage" work="$BUILD_DIR/_coverage-report"
    local all=()
    res_begin coverage
    if ! command -v lcov >/dev/null; then
        echo "lcov is not installed; install it with: ./manage.sh deps" >&2
        res_end 1
        return 1
    fi
    if ! { ensure_libs && cov_build "$dir"; }; then
        res_end 1
        return 1
    fi
    # Counters and reports of an earlier run would be taken for this run's.
    [ -d "$BUILD_DIR" ] || { echo "coverage: no directory: '$BUILD_DIR'" >&2; res_end 1; return 1; }
    ( cd "$BUILD_DIR" && rm -rf coverage _coverage-report )
    mkdir -p "$dir" "$work"
    find "$dir" -name '*.gcda' -delete
    for kind in $COV_KINDS; do
        cov_run "$kind" "$dir" || rc=1
    done
    lcov --capture --initial --directory "$dir" --output-file "$work/base.all" &&
    cov_extract "$work/base.all" "$work/base.info" || { res_end 1; return 1; }
    for kind in $COV_KINDS; do
        cov_report "$kind" "$dir" "$work" || { res_end 1; return 1; }
        all+=(--add-tracefile "$work/$kind.info")
    done
    lcov "${all[@]}" --output-file "$work/all.info" || { res_end 1; return 1; }
    echo "== per-file line coverage: all suites together =="
    lcov --list "$work/all.info" || { res_end 1; return 1; }
    echo "Line coverage of src/, all: $(lcov --summary "$work/all.info" | awk '/lines\.*:/ { print $2 }')"
    if command -v genhtml >/dev/null; then
        genhtml --quiet "$work/all.info" --output-directory "$work/html" || rc=1
        echo "HTML report: $work/html/index.html"
    fi
    res_end "$rc"
    return "$rc"
}

# ---------------------------------------------------------------------------
# Code quality (policies/code-design-model.md, "The measures are held by one
# static tool").  The tool is devboard-cli code-quality; nothing of it is here.
# Its configuration is code-quality.conf, its ratchet code-quality.allow.
# ---------------------------------------------------------------------------

# The commit of the last green check-deep of this tree.  CODE_QUALITY_SINCE
# overrides it (a fresh clone has no record).
QUALITY_GREEN="$BUILD_DIR/code-quality.green"

# code_quality <option...>: the tool on this tree.  Without it nothing was
# checked, so that is a failure and never a skip.
code_quality() {
    if ! command -v devboard-cli >/dev/null; then
        echo "code-quality: devboard-cli is not installed (package devboard); the check cannot be made" >&2
        return 1
    fi
    # The test sources include libptytest's headers.
    ensure_libs || return 1
    devboard-cli code-quality "$@" "$SCRIPT_DIR"
}

# The static test checks: scripts that read the sources and start no program
# under test.  They need no build.  Each takes the source directory and a
# scratch directory (only two of them use it).
STATIC_SCRIPTS="check_license check_headers check_roles check_platform check_private_names check_waits check_version"

# run_static: every static check, each to its end, every failure listed
# (policies/manage-sh-model.md).  The code quality ratchet: a new, grown or
# stale site and a new line of the allow file fail.  Non-zero when any failed.
run_static() {
    local failed=0 total=1 s scratch="$SCRIPT_DIR/build/static-$$"
    mkdir -p "$scratch"
    echo "static: code-quality"
    code_quality || { failed=$((failed + 1)); echo "FAIL static code-quality -: the code quality check is red" >&2; }
    for s in $STATIC_SCRIPTS; do
        total=$((total + 1))
        echo "static: $s"
        bash "$SCRIPT_DIR/tests/unit/$s.sh" "$SCRIPT_DIR" "$scratch" ||
            { failed=$((failed + 1)); echo "FAIL static $s -: $s failed" >&2; }
    done
    rm -rf "$SCRIPT_DIR/build/static-$$"
    echo "static: $total checks, $failed failed"
    [ "$failed" -eq 0 ]
}

# The full analysis of gate 2: fails when the listed sites grew since the last
# green check-deep.
run_quality_full() {
    local since="${CODE_QUALITY_SINCE:-}"
    if [ -z "$since" ] && [ -f "$QUALITY_GREEN" ]; then
        since="$(< "$QUALITY_GREEN")"
    fi
    code_quality --gate2 ${since:+--since "$since"}
}

# record_quality_green: after a green check-deep.  A tree without a commit has
# nothing to compare with later.
record_quality_green() {
    local head
    head="$(git -C "$SCRIPT_DIR" rev-parse --verify HEAD)" || {
        echo "check-deep: no commit to record as the last green one" >&2
        return 0
    }
    echo "$head" > "$QUALITY_GREEN"
}

# ---------------------------------------------------------------------------
# Packaging
#
# CPack builds the packages from the metadata in CMakeLists.txt.  Nothing
# about a package is decided here: no version, no dependency list, no file
# layout.  See policies/packaging-and-release-model.md.
# ---------------------------------------------------------------------------

do_package() {
    local kind="${1:-deb}" generators
    case "$kind" in
        deb) generators="DEB" ;;
        rpm) generators="RPM" ;;
        all) generators="DEB RPM" ;;
        *)
            echo "package: expected deb, rpm or all, got '$kind'" >&2
            return 1
            ;;
    esac

    # Emptied first: after a run the directory holds exactly that run's
    # packages, and after a failed run nothing.
    empty_pkg_dir
    build_release

    local g
    for g in $generators; do
        # umask 022 here, not left to the caller: CPack copies the umask of
        # whoever runs it into the directory modes of the package.  See
        # policies/packaging-and-release-model.md, "The umask leak".
        if ! ( umask 022; cd "$BUILD_DIR" && cpack -G "$g" --config CPackConfig.cmake ); then
            echo "package: cpack -G $g failed; $PKG_DIR left empty" >&2
            empty_pkg_dir
            return 1
        fi
    done

    # A package that is not lintian-clean is not a result.
    if [ "$generators" != "RPM" ] && [ -z "${PKG_LINTIAN_LATER:-}" ] && ! run_lintian; then
        echo "package: lintian refused the packages; $PKG_DIR left empty" >&2
        empty_pkg_dir
        return 1
    fi

    echo
    echo "Packages in $PKG_DIR:"
    find "$PKG_DIR" -mindepth 1 | sort
}

# tag-build VERSION: makes the annotated tag vVERSION (VERSION is the exact
# Debian version of the package, e.g. 1.0.0.139) on HEAD, locally.  It never
# pushes: the agent pushes it from the host with gh-push after the package
# build (policies/manage-sh-model.md).  package never tags.  The tag follows
# the version and never decides it (policies/packaging-and-release-model.md).
# Recreating the same tag at the same commit is fine; the same tag on another
# commit is refused.
do_tag_build() {
    local version="${1:-}" tag prev msg
    version="${version#v}"
    if [ -z "$version" ]; then
        echo "tag-build: VERSION missing (./manage.sh tag-build VERSION)" >&2
        return 2
    fi
    [ -e "$SCRIPT_DIR/.git" ] || { echo "tag-build: not a git checkout" >&2; return 1; }
    tag="v$version"
    if git -C "$SCRIPT_DIR" rev-parse -q --verify "refs/tags/$tag" > /dev/null; then
        if [ "$(git -C "$SCRIPT_DIR" rev-parse "$tag^{commit}")" != "$(git -C "$SCRIPT_DIR" rev-parse HEAD)" ]; then
            echo "tag-build: $tag exists on another commit" >&2
            return 1
        fi
    else
        prev="$(git -C "$SCRIPT_DIR" tag --list 'v*' --sort=-v:refname --merged HEAD | head -n 1)"
        msg="libtuikit $version"$'\n'"Tickets: $(git -C "$SCRIPT_DIR" log ${prev:+"$prev..HEAD"} --format=%B |
            { grep -oE '\bTUI-[0-9]+\b' || [ $? -eq 1 ]; } | sort -u -t- -k2,2n | paste -sd' ')"
        # The tagger is the author of the built commit when no identity is
        # configured (a container, a CI worker).
        GIT_COMMITTER_NAME="$(git -C "$SCRIPT_DIR" log -1 --format=%cn)" \
        GIT_COMMITTER_EMAIL="$(git -C "$SCRIPT_DIR" log -1 --format=%ce)" \
            git -C "$SCRIPT_DIR" tag -a "$tag" -m "$msg" || return 1
    fi
    echo "tag-build: $tag (local, not pushed)"
}

# Removes build/packages/ with everything in it and creates it again.
empty_pkg_dir() {
    [ -n "$BUILD_DIR" ] && [ "$PKG_DIR" = "$BUILD_DIR/packages" ] || {
        echo "package: unexpected package directory: '$PKG_DIR'" >&2
        return 1
    }
    mkdir -p "$BUILD_DIR"
    ( cd "$BUILD_DIR" && rm -rf packages )
    mkdir "$PKG_DIR"
}

run_lintian() {
    local deb rc=0 found=0
    for deb in "$PKG_DIR"/*.deb; do
        [ -f "$deb" ] || continue
        found=1
        echo "--- $(basename "$deb")"
        # The control fields must parse before anything else is worth checking.
        dpkg-deb -f "$deb" Package Version Depends XB-Git-Commit XB-Build-Date
        lintian --fail-on error,warning --info "$deb" || rc=1
        # The runtime package's shlibs must ask for "at least" this version:
        # "=" pins every dependant, and apt removes them on an upgrade.
        case "$(dpkg-deb -f "$deb" Package)" in
        libtuikit*-dev) ;;
        libtuikit[0-9]*)
            local shlibs
            shlibs="$(dpkg-deb -I "$deb" shlibs)"
            echo "shlibs: $shlibs"
            if ! grep -Eqx 'libtuikit [0-9.]+ libtuikit[0-9.]+ \(>= [0-9.]+\)' <<< "$shlibs"; then
                echo "lintian: $(basename "$deb"): shlibs must be 'libtuikit S libtuikitS (>= VERSION)'" >&2
                rc=1
            fi
            ;;
        esac
    done
    if [ "$found" -eq 0 ]; then
        echo "lintian: no .deb in $PKG_DIR" >&2
        return 1
    fi
    return "$rc"
}

# consumer -- the example, built and run against the content of the .deb
# packages: headers, pkg-config file, CMake package and shared library as a
# consuming project gets them.  The example's PTY test needs libptytest,
# which is a test dependency: the installed package (WORKSPACE_LIBS=system),
# or, in the bundled way, the submodule built and installed into a prefix of
# its own under the consumer tree, so that the example sees it as a package.
run_consumer() {
    local root="$BUILD_DIR_CONSUMER/root" deb found=0
    local ptyroot="$BUILD_DIR_CONSUMER/ptytest-root"
    # A fresh tree, so nothing from an earlier package can be picked up.
    if [ -d "$SCRIPT_DIR/build/_consumer" ]; then
        ( cd "$SCRIPT_DIR/build" && rm -rf _consumer )
    fi
    mkdir -p "$root"
    for deb in "$PKG_DIR"/*.deb; do
        [ -f "$deb" ] || continue
        found=1
        dpkg-deb -x "$deb" "$root"
    done
    if [ "$found" -eq 0 ]; then
        echo "consumer: no .deb in $PKG_DIR; run ./manage.sh package first" >&2
        return 1
    fi

    local libdir
    libdir="$(dirname "$(find "$root" -name 'libtuikit.so.*' -type f | head -n 1)")"
    local pc_dir="$libdir/pkgconfig"

    # libptytest: pt_cflags, pt_libs, pt_ld (a run-time path) and pt_prefix
    # (for find_package), from the system or from the submodule.
    local pt_cflags pt_libs pt_ld="" pt_prefix=""
    ensure_libs
    if [ "$(libs_mode)" = bundled ]; then
        echo "=== libptytest from the submodule ==="
        cmake -S "$SCRIPT_DIR/deps/libptytest" -B "$BUILD_DIR_CONSUMER/ptytest" \
              -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
              -DPTYTEST_BUILD_TESTS=OFF -DENABLE_COVERAGE=OFF
        cmake --build "$BUILD_DIR_CONSUMER/ptytest" --parallel "$JOBS"
        DESTDIR="$ptyroot" cmake --install "$BUILD_DIR_CONSUMER/ptytest"
        local pty_pc pty_lib
        pty_pc="$(dirname "$(find "$ptyroot" -name ptytest-0.1.pc | head -n 1)")"
        pty_lib="$(dirname "$(find "$ptyroot" -name 'libptytest.so.*' -type f | head -n 1)")"
        pt_cflags="$(PKG_CONFIG_SYSROOT_DIR="$ptyroot" PKG_CONFIG_LIBDIR="$pty_pc" \
                     pkg-config --cflags ptytest-0.1)"
        pt_libs="$(PKG_CONFIG_SYSROOT_DIR="$ptyroot" PKG_CONFIG_LIBDIR="$pty_pc" \
                   pkg-config --libs ptytest-0.1)"
        pt_ld=":$pty_lib"
        pt_prefix=";$ptyroot/usr"
    else
        pt_cflags="$(pkg-config --cflags ptytest-0.1)"
        pt_libs="$(pkg-config --libs ptytest-0.1)"
    fi

    echo "=== pkg-config ==="
    local cflags libs
    cflags="$(PKG_CONFIG_SYSROOT_DIR="$root" PKG_CONFIG_LIBDIR="$pc_dir" \
              pkg-config --cflags tuikit-0.3)"
    libs="$(PKG_CONFIG_SYSROOT_DIR="$root" PKG_CONFIG_LIBDIR="$pc_dir" \
            pkg-config --libs tuikit-0.3)"
    echo "cflags: $cflags"
    echo "libs:   $libs"
    # shellcheck disable=SC2086
    cc -std=c11 -Wall -Wextra -Werror $cflags -o "$BUILD_DIR_CONSUMER/tuikit-demo" \
       "$SCRIPT_DIR/examples/tuikit_demo.c" $libs
    # shellcheck disable=SC2086
    cc -std=c11 -Wall -Wextra -Werror $pt_cflags \
       -o "$BUILD_DIR_CONSUMER/test-tuikit-demo" \
       "$SCRIPT_DIR/examples/test_tuikit_demo.c" $pt_libs
    LD_LIBRARY_PATH="$libdir$pt_ld" timeout 300 \
        "$BUILD_DIR_CONSUMER/test-tuikit-demo" "$BUILD_DIR_CONSUMER/tuikit-demo"

    echo "=== CMake find_package ==="
    cmake -S "$SCRIPT_DIR/examples/consumer" -B "$BUILD_DIR_CONSUMER/cmake" \
          "-DCMAKE_PREFIX_PATH=$root/usr$pt_prefix"
    cmake --build "$BUILD_DIR_CONSUMER/cmake" --parallel "$JOBS"
    LD_LIBRARY_PATH="$libdir$pt_ld" timeout 300 \
        "$BUILD_DIR_CONSUMER/cmake/test-tuikit-demo" "$BUILD_DIR_CONSUMER/cmake/tuikit-demo"
}

# ---------------------------------------------------------------------------
# check -- every gate, each with its log, and a summary.
# ---------------------------------------------------------------------------

# changed_paths: the paths changed against the mainline (committed, staged,
# unstaged and untracked), one per line.  Fails when no mainline ref exists.
changed_paths() {
    local ref base=""
    for ref in $MAINLINE_REFS; do
        if git -C "$SCRIPT_DIR" rev-parse --verify -q "$ref^{commit}" > /dev/null; then
            base="$(git -C "$SCRIPT_DIR" merge-base HEAD "$ref")" || return 1
            break
        fi
    done
    [ -n "$base" ] || return 1
    git -C "$SCRIPT_DIR" diff --name-only "$base" || return 1
    git -C "$SCRIPT_DIR" ls-files --others --exclude-standard || return 1
}

# path_matches <path> <patterns>: the path matches one shell pattern.
path_matches() {
    local p="$1" pat
    for pat in $2; do
        # shellcheck disable=SC2254
        case "$p" in $pat) return 0 ;; esac
    done
    return 1
}

# qa1_gates: sets QA1_GATES, the gates this change needs.  Every changed path
# non-code: no suites.  Anything else, or no way to tell: all of QA 1.
qa1_gates() {
    local paths p code=0 packaged=0
    QA1_GATES="unit pty functional package lintian consumer"
    paths="$(changed_paths)" || {
        echo "check: no mainline to diff against ($MAINLINE_REFS); running all of QA 1" >&2
        return 0
    }
    [ -n "$paths" ] || return 0
    while IFS= read -r p; do
        if ! path_matches "$p" "$NON_CODE_PATHS"; then code=1; break; fi
        if path_matches "$p" "$PACKAGED_NON_CODE_PATHS"; then packaged=1; fi
    done <<< "$paths"
    [ "$code" -eq 0 ] || return 0
    echo "no code changed: suites skipped: unit pty functional consumer"
    QA1_GATES=""
    if [ "$packaged" -eq 1 ]; then
        QA1_GATES="package lintian"
        echo "packaged files changed: package checks run: $QA1_GATES"
    fi
}

# run_step <name>: one gate; its output is the step's.
run_step() {
    case "$1" in
        static)     run_static ;;
        code-quality) run_quality_full ;;
        unit)       run_unit ;;
        pty)        run_pty ;;
        functional) run_functional ;;
        valgrind)   run_valgrind ;;
        coverage)   run_coverage ;;
        package)    do_package all ;;
        lintian)    run_lintian ;;
        consumer)   run_consumer ;;
    esac
}

# gate_verdict <gate> <exit>: records it in RESULT and prints it.
gate_verdict() {
    local g="$1" rc="$2"
    if [ "$rc" -eq 0 ]; then
        RESULT[$g]=PASS
        printf '%-10s PASS\n' "$g"
    else
        RESULT[$g]="FAIL (exit $rc, see $BUILD_DIR/_logs/$g.log)"
        printf '%-10s FAIL\n' "$g"
        GATES_FAILED=$((GATES_FAILED + 1))
    fi
}

# gate_summary <gates>: the failed tests first, then the verdicts and the
# counts of the result files of this run (and of no earlier one).
gate_summary() {
    local g verb rf
    echo
    echo "=== summary ==="
    if [ -s "$FAILED_ALL" ]; then
        echo "failed tests:"
        sed 's/^/  /' "$FAILED_ALL"
    fi
    for g in $1; do printf '%-10s %s\n' "$g" "${RESULT[$g]}"; done
    for g in $1; do
        case "$g" in
            unit) verb=test ;;
            pty|functional|valgrind|coverage) verb="$g" ;;
            *) continue ;;
        esac
        rf="$RES_DIR/$verb.result"
        [ -f "$rf" ] || continue
        printf '%-12s %s assertions, %s failed\n' "$verb" \
               "$(sed -n 's/^assertions: //p' "$rf")" "$(sed -n 's/^failed: //p' "$rf")"
    done
}

# quality_failures <step> <log>: the FAIL lines of the code quality tool, in
# the shape of the list of failed tests.
quality_failures() {
    sed -n "s/^FAIL /FAIL $1 code-quality -: /p" "$2"
}

# run_gates <names>: the gates one after the other, each shown whole and kept
# in its log, and a summary.  Sets GATES_FAILED to the number of failed gates.
run_gates() {
    local logdir="$BUILD_DIR/_logs" gates="$1" g rc n=0 m=0
    local -A RESULT=()
    mkdir -p "$logdir"
    : > "$FAILED_ALL"
    GATES_FAILED=0
    # M is known before the first step: the gates this run really does.
    for g in $gates; do m=$((m + 1)); done
    for g in $gates; do
        # policies/manage-sh-model.md, "check and check-deep announce their
        # steps": one line per step, on its own line of the standard output.
        n=$((n + 1))
        echo "step $n/$m: $g"
        rc=0
        : > "$FAILED_LIST"
        run_step "$g" 2>&1 | tee "$logdir/$g.log" || rc=$?
        cat "$FAILED_LIST" >> "$FAILED_ALL"
        case "$g" in
            static|code-quality) quality_failures "$g" "$logdir/$g.log" >> "$FAILED_ALL" ;;
        esac
        gate_verdict "$g" "$rc"
    done
    gate_summary "$gates"
}

# package_lane: package, lintian and consumer, one after the other, each into
# its own log, the exit status into <log>.rc.  Lintian runs once, in its own
# step; packages it refuses are removed at the end of the lane.
package_lane() {
    local logdir="$BUILD_DIR/_logs" g rc lint=0
    for g in package lintian consumer; do
        # A subshell with its own "set -e", outside any "||" list: the step
        # functions rely on it.
        set +e
        ( set -e; PKG_LINTIAN_LATER=1; run_step "$g" ) > "$logdir/$g.log" 2>&1
        rc=$?
        set -e
        echo "$rc" > "$logdir/$g.log.rc"
        [ "$g" != lintian ] || lint="$rc"
    done
    if [ "$lint" -ne 0 ]; then
        echo "package: lintian refused the packages; $PKG_DIR left empty" >> "$logdir/lintian.log"
        empty_pkg_dir
    fi
}

# run_gate1: all of QA 1 (no static check: that is the static verb).  The suites of unit, pty and functional go through
# one queue; package, lintian and consumer are a lane beside it, counted as one
# of the cores (with one core it runs after the queue).
run_gate1() {
    local logdir="$BUILD_DIR/_logs" gates="unit pty functional package lintian consumer"
    local g verb rc n name built=0 lane="" all_jobs="$JOBS"
    local -A RESULT=() names=()
    local items=()
    mkdir -p "$logdir"
    : > "$FAILED_ALL"
    : > "$FAILED_LIST"
    GATES_FAILED=0
    for g in package lintian consumer; do
        rm -f "${logdir:?}/${g:?}.log" "${logdir:?}/${g:?}.log.rc"
    done
    test_tree
    # The three suite steps start together.
    echo "step 1/6: unit"
    echo "step 2/6: pty"
    echo "step 3/6: functional"
    for verb in test pty functional; do res_begin "$verb"; done
    if build_tests > "$logdir/build-tests.log" 2>&1; then built=1; fi
    cat "$logdir/build-tests.log"
    if [ "$all_jobs" -gt 1 ]; then
        JOBS=1
        package_lane &
        lane=$!
        JOBS=$((all_jobs - 1))
        TEST_WORKERS="$JOBS"
    fi
    if [ "$built" -eq 1 ]; then
        for g in unit pty functional; do
            names[$g]="$(list_names "$TREE" "^$g\$")" || names[$g]=""
            # shellcheck disable=SC2206
            items+=(${names[$g]})
        done
        queue_new
        with_test_env queue_run "" "$TREE" gate1 "${items[@]}" ||
            echo "FAIL gate1 queue -: the test queue failed ($logdir/collect-gate1.log:0)" >> "$FAILED_LIST"
        [ ! -d "$TREE/evidence" ] || echo "Evidence of failed assertions: $TREE/evidence"
    fi
    JOBS="$all_jobs"
    TEST_WORKERS="$all_jobs"
    for g in unit pty functional; do
        verb="$g"; [ "$g" != unit ] || verb=test
        RES_VERB="$verb"; RES_SUITES=()
        rc=0
        if [ "$built" -eq 0 ] || [ -z "${names[$g]}" ]; then
            rc=1
            echo "FAIL $g - -: the suites could not be built or listed ($logdir/build-tests.log:0)" >> "$FAILED_LIST"
        else
            # shellcheck disable=SC2086
            record_suites "$g" "" ${names[$g]} || rc=1
        fi
        res_end "$rc"
        {
            cat "$logdir/build-tests.log"
            for name in ${names[$g]:-}; do cat "$(suite_log "" "$name")"; done
        } > "$logdir/$g.log"
        gate_verdict "$g" "$rc"
    done
    cat "$FAILED_LIST" >> "$FAILED_ALL"
    if [ -n "$lane" ]; then wait "$lane"; else package_lane; fi
    n=3
    for g in package lintian consumer; do
        n=$((n + 1))
        echo "step $n/6: $g"
        rc=1
        [ ! -f "$logdir/$g.log" ] || cat "$logdir/$g.log"
        [ ! -f "$logdir/$g.log.rc" ] || rc="$(< "$logdir/$g.log.rc")"
        gate_verdict "$g" "$rc"
    done
    gate_summary "$gates"
}

# check is QA 1: unit, pty, functional and the package checks, the suites on
# a build without sanitizers; never valgrind, sanitizers or coverage.
run_check() {
    mkdir -p "$BUILD_DIR"
    qa1_gates
    if [ -n "$QA1_GATES" ]; then
        # A plain shell variable, not a prefix assignment: that would be
        # exported into the suites, and manage.sh runs itself in them.
        QA1_PLAIN=1
        case "$QA1_GATES" in
            unit*) run_gate1 ;;
            *) run_gates "$QA1_GATES" ;;
        esac
        QA1_PLAIN=""
        if [ "$GATES_FAILED" -ne 0 ]; then
            echo "$GATES_FAILED gate(s) failed."
            return 1
        fi
    fi
    echo "All gates passed."
}

# check-deep is QA 2: the full code quality analysis, the sanitizer build's
# suites, valgrind and coverage.
run_check_deep() {
    mkdir -p "$BUILD_DIR"
    run_gates "code-quality unit pty functional valgrind coverage"
    grep -h '^Line coverage' "$BUILD_DIR/_logs/coverage.log" || echo "  (no coverage figure found in the log)"
    if [ "$GATES_FAILED" -ne 0 ]; then
        echo "$GATES_FAILED gate(s) failed."
        return 1
    fi
    record_quality_green
    echo "All gates passed."
}

# ---------------------------------------------------------------------------
# Timing -- every verb that does work appends one line to build/timing.log:
#   <UTC ISO time> <verb> <whole seconds>s <ok|fail> <commit>[+]
# (+ = uncommitted changes).  timing KEY keeps in build/timing.posted the
# record it last posted per key, and posts only a different record.
# The script measures, never the person (policies/manage-sh-model.md).
# ---------------------------------------------------------------------------

TIMING_LOG="$BUILD_DIR/timing.log"
TIMING_POSTED="$BUILD_DIR/timing.posted"
TIMING_VERB=""
TIMING_START=0

# The record is written by an EXIT trap, not by a wrapper around the verb:
# a function called in an "||" list runs without "set -e", and the verbs
# rely on it.  The trap sees the exit status of the verb, ok or not.
timing_record() {
    local rc=$? secs state=ok commit
    trap - EXIT
    # A result file still "running" is made final: a path that did not end
    # the verb itself (an interrupted run) leaves no stale answer.
    if [ -n "$RES_VERB" ]; then res_end "$rc"; fi
    secs=$(( $(date +%s) - TIMING_START ))
    [ "$rc" -eq 0 ] || state=fail
    commit="$(short_commit)"
    mkdir -p "$BUILD_DIR"
    printf '%s %s %ss %s %s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" \
           "$TIMING_VERB" "$secs" "$state" "$commit" >> "$TIMING_LOG"
    exit "$rc"
}

# timed <verb> [--list]: from here to the end of the script, the run is timed;
# a listing runs nothing, so it is not timed and leaves no build/ behind.
timed() {
    [ "${2:-}" != --list ] || return 0
    TIMING_VERB="$1"
    TIMING_START="$(date +%s)"
    trap timing_record EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
}

# timing_line: the gate line from the latest successful run of each verb of
# the gate (check, package, install); a part that did not run through this
# script is left out.  The line names the gate and the project, and the ticket
# when a key is given: "Gate 1 (PROJECT, KEY-N): ...".  Prints
# "Gate 1 (PROJECT, KEY-N): not measured" and fails without any measurement.
timing_line() {
    local key="${1:-}" line="" who
    who="$(basename "$SCRIPT_DIR")"
    [ -z "$key" ] || who="$who, $key"
    if [ -s "$TIMING_LOG" ]; then
        line="$(awk -v who="$who" '
            $4 == "ok" { v = $2; s = $3; sub("s$", "", s); last[v] = s }
            END {
                n = split("check package install", order, " ")
                total = 0; parts = ""; found = 0
                for (i = 1; i <= n; i++) {
                    v = order[i]
                    if (v in last) {
                        total += last[v]; found = 1
                        parts = parts (parts == "" ? "" : ", ") v " " last[v] "s"
                    }
                }
                if (found) printf "Gate 1 (%s): %ds (%s)\n", who, total, parts
            }' "$TIMING_LOG")"
    fi
    if [ -z "$line" ]; then
        echo "Gate 1 ($who): not measured"
        return 1
    fi
    echo "$line"
}

# timing_used: the log lines the gate line is made from (the latest ok line
# of each verb of the gate), joined with ";" -- the measured record.
timing_used() {
    awk '
        $4 == "ok" { last[$2] = $0 }
        END {
            n = split("check package install", order, " ")
            for (i = 1; i <= n; i++)
                if (order[i] in last) {
                    printf "%s%s", (out ? ";" : ""), last[order[i]]
                    out = 1
                }
        }' "$TIMING_LOG"
}

do_timing() {
    local key="${1:-}" line rc=0 record previous=""
    line="$(timing_line "$key")" || rc=$?
    echo "$line"
    [ "$rc" -eq 0 ] || return "$rc"
    if [ -n "$key" ]; then
        record="$(timing_used)"
        if [ -f "$TIMING_POSTED" ]; then
            previous="$(awk -v k="$key" -F'\t' '$1 == k { r = $2 } END { print r }' "$TIMING_POSTED")"
        fi
        if [ "$record" = "$previous" ]; then
            echo "timing: this record is already posted on $key; nothing posted."
            return 0
        fi
        issue-cli issue comment "$key" "$line"
        : > "$TIMING_POSTED.new"
        if [ -f "$TIMING_POSTED" ]; then
            awk -v k="$key" -F'\t' '$1 != k' "$TIMING_POSTED" > "$TIMING_POSTED.new"
        fi
        printf '%s\t%s\n' "$key" "$record" >> "$TIMING_POSTED.new"
        mv "$TIMING_POSTED.new" "$TIMING_POSTED"
    fi
}

clean() {
    # Enter the directory, then delete a literal name: a recursive delete
    # never takes a bare variable.  The guard matters: "cd ''" succeeds and
    # changes nothing.
    [ -n "$SCRIPT_DIR" ] && [ -d "$SCRIPT_DIR" ] || {
        echo "clean: SCRIPT_DIR is not a directory: '$SCRIPT_DIR'" >&2
        return 1
    }
    ( cd "$SCRIPT_DIR" && rm -rf build )
    echo "Cleaned."
}

cmd="${1:-help}"
[ $# -gt 0 ] && shift
case "$cmd" in
    deps)      install_deps ;;
    test-base) test_base ;;
    build)     timed build; build_release ;;
    debug)     timed debug; build_debug ;;
    test)      timed test "${1:-}"; run_unit "$@" ;;
    pty)       timed pty "${1:-}"; run_pty "$@" ;;
    functional) timed functional "${1:-}"; run_functional "$@" ;;
    coverage)  timed coverage; run_coverage ;;
    valgrind)  timed valgrind; run_valgrind ;;
    static)    timed static; run_static ;;
    consumer)  timed consumer; run_consumer ;;
    check)     timed check; run_check ;;
    check-deep) timed check-deep; run_check_deep ;;
    package)   timed package; do_package "${1:-deb}" ;;
    tag-build) do_tag_build "$@" ;;
    timing)    do_timing "$@" ;;
    clean)     clean ;;
    help|-h|--help) usage ;;
    *)
        echo "unknown command: $cmd" >&2
        usage >&2
        exit 2
        ;;
esac
