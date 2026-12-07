#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-12-07
# Functional test: tools/gen-width.c writes the committed src/width_table.c.
# Usage: gen_width.sh <gen-width> <source dir> <scratch dir>
set -euo pipefail
GEN="$1" SRC="$2" OUT="$3/gen-width"
run=0 failed=0
pass() { run=$((run + 1)); echo "  ok: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }
mkdir -p "$OUT"
rm -f "${OUT:?}/file.c" "${OUT:?}/stdout.c"

if "$GEN" "$OUT/file.c"; then pass "writes the named file"; else fail "writes the named file"; fi
if cmp "$SRC/src/width_table.c" "$OUT/file.c"; then pass "the file is the committed table"
else fail "the file is the committed table (cmake --build <dir> --target regen-width)"; fi
if "$GEN" > "$OUT/stdout.c"; then pass "writes the standard output"; else fail "writes the standard output"; fi
if cmp "$OUT/file.c" "$OUT/stdout.c"; then pass "both outputs are the same"; else fail "both outputs are the same"; fi

# expect_error <what> <path>: status 1 and a message that names the path.
expect_error() {
    local rc=0 msg
    msg="$("$GEN" "$2" 2>&1)" || rc=$?
    case "$rc $msg" in
        "1 $2: "*) pass "$1" ;;
        *) fail "$1: status $rc, '$msg'" ;;
    esac
}
expect_error "a file that cannot be opened is an error" "$OUT/no-such-directory/table.c"
expect_error "a file that cannot be written is an error" /dev/full

echo "gen_width: $run checks, $failed failed"
[ "$failed" -eq 0 ]
