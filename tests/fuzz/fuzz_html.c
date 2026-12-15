/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-15 */
/* TUI-170: the fuzz target of the HTML renderer (pages and messages of other users).  Usage: fuzz_html INPUT-FILE.  The security sweep runs it under afl++; gate 1 replays
 * tests/fuzz/seeds/fuzz_html/ and the stored crash inputs of tests/fuzz/crashes/fuzz_html/ (functional.run-fuzz-replay). */

#include "fuzz_input.h"
#include <tuikit/tuikit.h>
#include <string.h>

int main(int argc, char **argv)
{
    size_t n = 0;
    char *in = fuzz_read_input(argc, argv, "fuzz_html", &n);
    if (!in) return 2;
    for (int w = 1; w <= 80; w += 39) {
        tui_buf b;
        tui_buf_init(&b);
        (void)tui_html_render(in, w, 1, &b);
        tui_buf_free(&b);
    }
    free(in);
    return 0;
}
