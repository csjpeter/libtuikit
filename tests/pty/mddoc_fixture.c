/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* The demo of the Markdown document box: a file with headings, a list, a table, code and links. */

/*
 * mddoc-fixture FILE [dialog]
 *
 * Shows FILE in a tui_mddoc box, full screen, or as a dialog over a plain
 * screen with the argument "dialog".  The program ends when the box closes:
 * status 0 when it was closed (back from the first file), 3 on ctrl-c.
 */

#include "tuikit/tuikit.h"

#include <stdio.h>
#include <string.h>

/* One frame: the screen under the box, the box, out to the terminal. */
static void frame(tui_term *t, tui_screen *scr, tui_buf *out, tui_mddoc *doc) {
    tui_canvas all = tui_canvas_of(scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_canvas_put(all, 0, 0, "The program under the box", TUI_STYLE_DEFAULT);
    tui_mddoc_render(doc, all);
    tui_screen_render(scr, out);
    tui_term_flush_buf(t, out);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: mddoc-fixture FILE [dialog]\n");
        return 2;
    }
    tui_mddoc doc;
    if (tui_mddoc_open_file(&doc, "Guide", argv[1]) != 0) {
        perror(argv[1]);
        return 2;
    }
    tui_mddoc_set_dialog(&doc, argc > 2 && !strcmp(argv[2], "dialog"));
    tui_term_opts o;
    tui_term_opts_init(&o);
    tui_term *t = tui_term_open(&o);
    int rows = 0, cols = 0;
    if (!t || tui_term_size(t, &rows, &cols) != 0) {
        perror("mddoc-fixture");
        return 2;
    }
    tui_screen *scr = tui_screen_new(rows, cols);
    tui_buf out;
    tui_buf_init(&out);
    tui_dialog_state st = TUI_DIALOG_OPEN;
    while (st == TUI_DIALOG_OPEN) {
        frame(t, scr, &out, &doc);
        tui_event ev;
        if (tui_term_wait(t, -1, NULL, 0, &ev) != 1 || ev.type == TUI_EV_HANGUP) break;
        if (ev.type == TUI_EV_RESIZE) tui_screen_resize(scr, ev.rows, ev.cols);
        st = tui_mddoc_handle(&doc, &ev);
    }
    tui_mddoc_free(&doc);
    tui_buf_free(&out);
    tui_screen_free(scr);
    tui_term_close(t);
    return st == TUI_DIALOG_CANCELLED ? 3 : 0;
}
