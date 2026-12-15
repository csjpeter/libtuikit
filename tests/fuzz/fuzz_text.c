/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-15 */
/* TUI-170: the fuzz target of the UTF-8 decoder and the width functions.  Usage: fuzz_text INPUT-FILE.  The security sweep runs it under afl++; gate 1 replays
 * tests/fuzz/seeds/fuzz_text/ and the stored crash inputs of tests/fuzz/crashes/fuzz_text/ (functional.run-fuzz-replay). */

#include "fuzz_input.h"
#include <tuikit/tuikit.h>
#include <string.h>

int main(int argc, char **argv)
{
    size_t n = 0;
    char *in = fuzz_read_input(argc, argv, "fuzz_text", &n);
    if (!in) return 2;
    (void)tui_str_width(in);
    (void)tui_strn_width(in, n);
    int used;
    (void)tui_str_fit(in, 10, &used);
    char out[32];
    (void)tui_str_fit_ellipsis(in, 8, out, sizeof out);
    for (size_t i = 0; i < n;) {
        uint32_t cp;
        int l = tui_utf8_decode(in + i, n - i, &cp);
        if (l <= 0) { i++; continue; }
        (void)tui_cp_width(cp);
        (void)tui_cp_sanitize(cp);
        i += (size_t)l;
    }
    free(in);
    return 0;
}
