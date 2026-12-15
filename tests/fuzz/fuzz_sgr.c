/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-15 */
/* TUI-170: the fuzz target of the SGR viewer (command output with escape sequences).  Usage: fuzz_sgr INPUT-FILE.  The security sweep runs it under afl++; gate 1 replays
 * tests/fuzz/seeds/fuzz_sgr/ and the stored crash inputs of tests/fuzz/crashes/fuzz_sgr/ (functional.run-fuzz-replay). */

#include "fuzz_input.h"
#include <tuikit/tuikit.h>
#include <string.h>

int main(int argc, char **argv)
{
    size_t n = 0;
    char *in = fuzz_read_input(argc, argv, "fuzz_sgr", &n);
    if (!in) return 2;
    tui_sgrview sv;
    tui_sgrview_init(&sv);
    (void)tui_sgrview_set_text(&sv, in);
    (void)tui_sgrview_lines(&sv);
    tui_sgrview_free(&sv);
    free(in);
    return 0;
}
