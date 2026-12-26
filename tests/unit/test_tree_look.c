/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-26 */
/* Unit tests of the look and Enter of tui_tree: depth, marker, colours (TUI-184). */

/*
 * policies/tui-interface-model.md, "Trees": the depth before the marker, a
 * branch bold in the accent colour and a leaf plain (the selection's
 * background over both), Enter on a branch the program marks as having no
 * view of its own.
 */

#include "test_helpers.h"
#include "tuikit/tree.h"

#include <errno.h>
#include <string.h>

int g_tests_run = 0;
int g_tests_failed = 0;

/* 0 R  1 R1  2 R1a  3 R1a1  4 R2 (a leaf)  5 S (a branch with no children now) */
static const tui_treerow g_rows[] = {
    { "R", 0, 2 }, { "R1", 1, 1 }, { "R1a", 2, 1 }, { "R1a1", 3, 0 }, { "R2", 1, 0 }, { "S", 0, 0 } };
#define N_ROWS 6

static void load(tui_tree *t) {
    tui_tree_init(t);
    ASSERT_EQ_INT(tui_tree_set_rows(t, g_rows, N_ROWS), 0, "set_rows");
}

static tui_event enter_ev(void) {
    tui_event e;
    memset(&e, 0, sizeof e);
    e.type = TUI_EV_KEY;
    e.key = TUI_KEY_ENTER;
    return e;
}

static void test_text_at_depths(void) {
    tui_tree t;
    load(&t);
    tui_tree_open_all(&t);
    char out[64];
    static const char *const want[] = { "- R", "  - R1", "    - R1a", "        R1a1", "    R2", "  S" };
    static const char *const label[] = { "R", "R1", "R1a", "R1a1", "R2", "S" };
    for (int r = 0; r < N_ROWS; r++) {
        int n = tui_tree_text(&t, r, label[r], out, sizeof out);
        ASSERT_EQ_STR(out, want[r], "depth, marker, label");
        ASSERT_EQ_INT(n, (int)strlen(want[r]), "length");
    }
    tui_tree_close_all(&t);
    tui_tree_text(&t, 0, "R", out, sizeof out);
    ASSERT_EQ_STR(out, "+ R", "closed marker");
    /* Truncation as snprintf, no label, bad arguments. */
    ASSERT_EQ_INT(tui_tree_text(&t, 3, "abcdef", out, 5), 14, "full length");
    ASSERT_EQ_STR(out, "    ", "truncated");
    ASSERT_EQ_INT(tui_tree_text(&t, 0, NULL, out, sizeof out), 2, "no label");
    ASSERT_EQ_INT(tui_tree_text(&t, 0, "x", NULL, 0), 3, "no buffer, size 0");
    ASSERT_EQ_INT(tui_tree_text(&t, 9, "x", out, sizeof out), -1, "no such row");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_tree_text(NULL, 0, "x", out, sizeof out), -1, "no tree");
    ASSERT_EQ_INT(tui_tree_text(&t, 0, "x", NULL, 4), -1, "no buffer");
    tui_tree_free(&t);
}

static void test_style(void) {
    tui_tree t;
    load(&t);
    tui_style plain = TUI_STYLE_DEFAULT;
    plain.bg = TUI_BLUE;
    tui_style br = tui_tree_row_style(&t, 0, plain);
    ASSERT_EQ_INT(br.attrs, TUI_ATTR_BOLD, "a branch is bold");
    ASSERT_EQ_INT(br.fg == TUI_STYLE_ACCENT.fg, 1, "in the accent colour");
    ASSERT_EQ_INT(br.bg == TUI_BLUE, 1, "the background is kept");
    ASSERT_EQ_INT(tui_tree_row_style(&t, 4, plain).attrs, 0, "a leaf is plain");
    ASSERT_EQ_INT(tui_tree_row_style(&t, 4, plain).fg == plain.fg, 1, "leaf colour");
    ASSERT_EQ_INT(tui_tree_row_style(&t, 5, plain).attrs, 0, "no children: a leaf");
    ASSERT_EQ_INT(tui_tree_set_flags(&t, 5, TUI_TREE_BRANCH), 0, "flag a branch");
    ASSERT_EQ_INT(tui_tree_row_style(&t, 5, plain).attrs, TUI_ATTR_BOLD, "flagged: a branch");
    ASSERT_EQ_INT(tui_tree_row_style(&t, -1, plain).attrs, 0, "no such row");
    ASSERT_EQ_INT(tui_tree_row_style(NULL, 0, plain).attrs, 0, "no tree");
    tui_tree_free(&t);
}

static void test_flags_errors(void) {
    tui_tree t;
    load(&t);
    ASSERT_EQ_INT(tui_tree_set_flags(&t, 6, 0), -1, "no such row");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_tree_set_flags(&t, 0, 4), -1, "unknown bit");
    ASSERT_EQ_INT(tui_tree_set_flags(NULL, 0, 0), -1, "no tree");
    tui_tree_set_flags(&t, 0, TUI_TREE_ENTER_TOGGLES);
    tui_tree_set_rows(&t, g_rows, N_ROWS);
    tui_event e = enter_ev();
    ASSERT_EQ_INT(tui_tree_handle(&t, &e), 0, "a reload clears the flags");
    tui_tree_free(&t);
}

/* Enter at depths 0 to 3. */
static void test_enter_toggles(void) {
    tui_tree t;
    load(&t);
    tui_event e = enter_ev();
    ASSERT_EQ_INT(tui_tree_handle(&t, &e), 0, "not marked: Enter is the program's");
    ASSERT_EQ_INT(tui_tree_is_open(&t, 0), 0, "still closed");
    for (int r = 0; r < N_ROWS; r++) tui_tree_set_flags(&t, r, TUI_TREE_ENTER_TOGGLES);
    for (int depth = 0; depth <= 2; depth++) { /* the branches: rows 0, 1, 2 */
        tui_tree_select_row(&t, depth);
        ASSERT_EQ_INT(tui_tree_selected_row(&t), depth, "selected");
        ASSERT_EQ_INT(tui_tree_handle(&t, &e), 1, "Enter on a marked branch");
        ASSERT_EQ_INT(tui_tree_is_open(&t, depth), 1, "opens");
        ASSERT_EQ_INT(tui_tree_handle(&t, &e), 1, "Enter again");
        ASSERT_EQ_INT(tui_tree_is_open(&t, depth), 0, "closes");
        tui_tree_set_open(&t, depth, 1);
    }
    tui_tree_select_row(&t, 3); /* depth 3: a leaf */
    ASSERT_EQ_INT(tui_tree_handle(&t, &e), 0, "a leaf: Enter is the program's");
    tui_tree_select_row(&t, 5); /* no children, even flagged */
    ASSERT_EQ_INT(tui_tree_handle(&t, &e), 0, "no children: nothing to toggle");
    e.mods = TUI_MOD_CTRL;
    tui_tree_select_row(&t, 0);
    ASSERT_EQ_INT(tui_tree_handle(&t, &e), 0, "a modified Enter is not used");
    tui_tree_free(&t);
}

static void test_render_look(void) {
    tui_tree t;
    load(&t);
    tui_tree_open_all(&t);
    tui_tree_set_flags(&t, 5, TUI_TREE_BRANCH);
    tui_screen *scr = tui_screen_new(7, 20);
    tui_buf buf;
    tui_buf_init(&buf);
    PtySession *s = pty_open(20, 7);
    ASSERT(scr && s, "open");
    tui_tree_render(&t, tui_canvas_of(scr), TUI_STYLE_DEFAULT, TUI_STYLE_SELECTION, NULL, NULL);
    tui_screen_render(scr, &buf);
    pty_feed(s, buf.data, buf.len);
    char row[64];
    static const char *const want[] = { "-", "  -", "    -", "", "", "" };
    for (int r = 0; r < N_ROWS; r++)
        ASSERT_EQ_STR(pty_row_text(s, r, row, sizeof row), want[r], "depth before the marker");
    int accent = pty_cell_fg(s, 1, 2); /* the marker of R1, a branch */
    ASSERT_CELL_ATTR(s, 1, 2, PTY_ATTR_BOLD);
    ASSERT_CELL_ATTR(s, 2, 4, PTY_ATTR_BOLD);
    ASSERT_CELL_ATTR(s, 5, 0, PTY_ATTR_BOLD);          /* flagged, no children */
    ASSERT_CELL_ATTR_EQ(s, 3, 6, PTY_ATTR_NONE);       /* a leaf's cell */
    ASSERT_CELL_ATTR_EQ(s, 4, 4, PTY_ATTR_NONE);
    ASSERT(pty_cell_fg(s, 3, 6) != accent, "the leaf is not in the accent colour");
    /* The selected branch keeps the colours over the selection's background. */
    tui_style sel = tui_tree_row_style(&t, 0, TUI_STYLE_SELECTION);
    ASSERT_CELL_ATTR(s, 0, 0, PTY_ATTR_BOLD);
    ASSERT_EQ_INT(pty_cell_bg(s, 0, 0) == pty_cell_bg(s, 0, 10), 1, "the selection's bar");
    ASSERT_EQ_INT(sel.fg == TUI_STYLE_ACCENT.fg, 1, "selected: accent colour");
    pty_close(s);
    tui_buf_free(&buf);
    tui_screen_free(scr);
    tui_tree_free(&t);
}

static const TestCase tests[] = {
    TEST_CASE(test_text_at_depths),
    TEST_CASE(test_style),
    TEST_CASE(test_flags_errors),
    TEST_CASE(test_enter_toggles),
    TEST_CASE(test_render_look),
};

int main(int argc, char **argv) {
    return RUN_SUITE("tree-look", tests, 40);
}
