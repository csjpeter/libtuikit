/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-15 */
/* TUI-170: the fuzz target of the terminal input decoder (bytes read from the terminal).  Usage: fuzz_decoder INPUT-FILE.  The security sweep runs it under afl++; gate 1 replays
 * tests/fuzz/seeds/fuzz_decoder/ and the stored crash inputs of tests/fuzz/crashes/fuzz_decoder/ (functional.run-fuzz-replay). */

#include "fuzz_input.h"
#include <tuikit/tuikit.h>
#include <string.h>

int main(int argc, char **argv)
{
    size_t n = 0;
    char *in = fuzz_read_input(argc, argv, "fuzz_decoder", &n);
    if (!in) return 2;
    tui_decoder d;
    tui_event ev;
    tui_decoder_init(&d);
    for (size_t off = 0; off < n;) {
        size_t took = tui_decoder_feed(&d, in + off, n - off);
        off += took;
        while (tui_decoder_next(&d, &ev) > 0) { }
        if (took == 0) break;
    }
    (void)tui_decoder_timeout(&d, &ev);
    tui_decoder_free(&d);
    free(in);
    return 0;
}
