#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-10-29
# Functional test: manage.sh has no test-base verb (policies/manage-sh-model.md).
# The verb exits 2 as an unknown command, is not in help, and deps has no part of it.
# Usage: no_test_base.sh <source dir> <scratch dir>
set -euo pipefail
SRC="$1"
run=0 failed=0
pass() { run=$((run + 1)); echo "  ok: $1"; }
fail() { run=$((run + 1)); failed=$((failed + 1)); echo "  FAIL: $1" >&2; }

rc=0
out="$("$SRC/manage.sh" test-base 2>&1)" || rc=$?
[ "$rc" -eq 2 ] && pass "test-base exits 2" || fail "test-base exits 2 (got $rc)"
case "$out" in *"unknown command: test-base"*) pass "names it unknown" ;; *) fail "names it unknown: $out" ;; esac
"$SRC/manage.sh" help | grep -q 'test-base' && fail "help lists test-base" || pass "help does not list test-base"
grep -q 'test_base' "$SRC/manage.sh" && fail "manage.sh has test_base" || pass "manage.sh has no test_base"
echo "no_test_base: $run checks, $failed failed"
[ "$failed" -eq 0 ]
