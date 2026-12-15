/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-15 */
/* TUI-170: the fuzz target of the Markdown renderer and viewer (documents of other users).  Usage: fuzz_md INPUT-FILE.  The security sweep runs it under afl++; gate 1 replays
 * tests/fuzz/seeds/fuzz_md/ and the stored crash inputs of tests/fuzz/crashes/fuzz_md/ (functional.run-fuzz-replay). */

#include "fuzz_input.h"
#include <tuikit/tuikit.h>
#include <string.h>

int main(int argc, char **argv)
{
    size_t n = 0;
    char *in = fuzz_read_input(argc, argv, "fuzz_md", &n);
    if (!in) return 2;
    for (int w = 1; w <= 80; w += 39) {
        tui_buf b;
        tui_buf_init(&b);
        (void)tui_md_render(in, w, 1, &b);
        tui_buf_free(&b);
        tui_buf_init(&b);
        if (tui_md_render_marked(in, w, &b) == 0) {
            tui_buf p;
            tui_buf_init(&p);
            (void)tui_md_strip_marks(b.data, &p);
            tui_buf_free(&p);
        }
        tui_buf_free(&b);
    }
    tui_mdview mv;
    tui_mdview_init(&mv);
    (void)tui_mdview_set_text(&mv, in);
    (void)tui_mdview_lines(&mv);
    tui_mdview_free(&mv);
    free(in);
    return 0;
}
