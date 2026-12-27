#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-12-27
# Checks that tuikit-gallery has a page for every public widget header.
#
# TUI-185.  The gallery lists its pages with --list ("header<TAB>title").  Every
# header of include/tuikit/ must have a page, except the headers that are not
# widgets, which are named here.  The check is also tried on a header that has
# no page (it must fail), and a page for a header that does not exist fails too.
#
# Usage: check_gallery.sh <tuikit-gallery> <source dir> <scratch dir>
set -euo pipefail

gallery="$1"
src="$2"
scratch="$3"
failed=0 run=0
fail() { failed=$((failed + 1)); echo "FAIL: $1" >&2; }

# The headers that are not widgets (the ticket's list).
non_widgets="api buf canvas event term tty text screen tuikit mddoc viewdoc"

[ -x "$gallery" ] || { echo "FAIL: no such program: $gallery" >&2; exit 1; }
pages=$("$gallery" --list)
[ -n "$pages" ] || { echo "FAIL: the gallery lists no page" >&2; exit 1; }

# check_headers DIR: prints a line for each header without a page; the status is their number.
check_headers() {
    local dir="$1" problems=0 h name
    for h in "$dir"/*.h; do
        name=$(basename "$h" .h)
        case " $non_widgets " in *" $name "*) continue ;; esac
        if ! printf '%s\n' "$pages" | cut -f1 | grep -qx "$name"; then
            echo "the widget header $name.h has no page in tuikit-gallery"
            problems=$((problems + 1))
        fi
    done
    return "$problems"
}

# 1. the real headers
run=$((run + 1))
if out=$(check_headers "$src/include/tuikit"); then :; else fail "$out"; fi

# 2. a header with no page is found
tmp="$scratch/gallery-check-$$"
mkdir -p "$tmp"
touch "$tmp/newwidget.h" "$tmp/listview.h" "$tmp/api.h"
run=$((run + 1))
if out=$(check_headers "$tmp"); then
    fail "a widget header with no page passed"
elif [ "$out" != "the widget header newwidget.h has no page in tuikit-gallery" ]; then
    fail "wrong complaint for a header with no page: $out"
fi
rm -f "$tmp/newwidget.h" "$tmp/listview.h" "$tmp/api.h"
rmdir "$tmp"

# 3. every page and every non-widget names a header that exists
while IFS=$'\t' read -r header title; do
    run=$((run + 1))
    [ -f "$src/include/tuikit/$header.h" ] || fail "the page \"$title\" names $header.h, which does not exist"
done <<< "$pages"
for name in $non_widgets; do
    run=$((run + 1))
    [ -f "$src/include/tuikit/$name.h" ] || fail "the non-widget list names $name.h, which does not exist"
    if printf '%s\n' "$pages" | cut -f1 | grep -qx "$name"; then fail "$name.h is listed as no widget and has a page"; fi
done

echo "Assertions run:   $run"
echo "Assertions failed:$failed"
[ "$failed" -eq 0 ]
