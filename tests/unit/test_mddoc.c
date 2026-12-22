/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* Unit tests of tui_mddoc: the box, the keys, search, contents, links between files, back. */

/*
 * The box is drawn into a screen whose bytes go to libptytest's emulator, and
 * the cells (text, colour, attributes) are compared there.  The documents are
 * tests/data/mddoc/guide.md and other.md.
 */

#include "test_helpers.h"
#include "faults.h"
#include "../../src/internal.h"
#include "tuikit/tuikit.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int g_tests_run = 0;
int g_tests_failed = 0;

#define DATA TUIKIT_SOURCE_DIR "/tests/data/mddoc"

typedef struct { tui_screen *scr; tui_buf buf; PtySession *s; } Fx;

static int fx_open(Fx *f, int rows, int cols) {
    f->scr = tui_screen_new(rows, cols);
    tui_buf_init(&f->buf);
    f->s = pty_open(cols, rows);
    return (f->scr && f->s) ? 0 : -1;
}

/* Draws the box on a cleared screen and shows it to a fresh emulator. */
static void fx_draw(Fx *f, tui_mddoc *d) {
    int rows = tui_screen_rows(f->scr), cols = tui_screen_cols(f->scr);
    tui_canvas all = tui_canvas_of(f->scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_mddoc_render(d, all);
    tui_buf_reset(&f->buf);
    tui_screen_invalidate(f->scr);
    tui_screen_render(f->scr, &f->buf);
    pty_close(f->s);
    f->s = pty_open(cols, rows);
    pty_feed(f->s, f->buf.data, f->buf.len);
}

static void fx_close(Fx *f) {
    tui_screen_free(f->scr);
    tui_buf_free(&f->buf);
    if (f->s) pty_close(f->s);
}

static tui_event key(uint32_t cp) {
    tui_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_KEY;
    ev.key = TUI_KEY_CHAR;
    ev.cp = cp;
    ev.utf8[0] = (char)cp;
    return ev;
}

static tui_event special(tui_key k, unsigned mods) {
    tui_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_KEY;
    ev.key = k;
    ev.mods = mods;
    return ev;
}

static tui_dialog_state press(tui_mddoc *d, uint32_t cp) {
    tui_event ev = key(cp);
    return tui_mddoc_handle(d, &ev);
}

static tui_dialog_state press_key(tui_mddoc *d, tui_key k, unsigned mods) {
    tui_event ev = special(k, mods);
    return tui_mddoc_handle(d, &ev);
}

static void type(tui_mddoc *d, const char *s) {
    for (; *s; s++) press(d, (unsigned char)*s);
}

/* The first line of the view's rendering that holds @p needle, or -1. */
static int line_with(tui_mddoc *d, const char *needle) {
    tui_mdview *mv = tui_mddoc_view(d);
    for (int i = 0; i < mv->nlines; i++) {
        char line[512];
        size_t n = mv->lines[i].len < sizeof line - 1 ? mv->lines[i].len : sizeof line - 1;
        memcpy(line, mv->text.data + mv->lines[i].start, n);
        line[n] = '\0';
        if (strstr(line, needle)) return i;
    }
    return -1;
}

/* The screen column where @p needle starts on row @p row, or -1. */
static int col_of(PtySession *s, int row, const char *needle) {
    char buf[1024];
    pty_row_text(s, row, buf, sizeof buf);
    const char *p = strstr(buf, needle);
    if (!p) return -1;
    int col = 0;
    for (const char *q = buf; q < p; q++)
        if (((unsigned char)*q & 0xC0) != 0x80) col++;     /* one cell per character here */
    return col;
}

/* Whether the cell at @p col looks other than the one at @p ref: colours or attributes. */
static int unlike(PtySession *s, int row, int col, int ref) {
    return pty_cell_bg(s, row, col) != pty_cell_bg(s, row, ref) ||
           pty_cell_fg(s, row, col) != pty_cell_fg(s, row, ref) ||
           pty_cell_attr(s, row, col) != pty_cell_attr(s, row, ref);
}

/* Row @p row without the trailing blanks and the scroll bar in the last column. */
static const char *body_row(PtySession *s, int row) {
    static char buf[1024];
    pty_row_text(s, row, buf, sizeof buf);
    char *bar = strstr(buf, "\xE2\x96\x88");
    if (!bar) bar = strstr(buf, "\xE2\x94\x82");
    if (bar && bar[3] == '\0') *bar = '\0';
    size_t n = strlen(buf);
    while (n && buf[n - 1] == ' ') buf[--n] = '\0';
    return buf;
}

static const char *ends(const char *path, const char *tail) {
    size_t n = path ? strlen(path) : 0, t = strlen(tail);
    return n >= t && !strcmp(path + n - t, tail) ? "yes" : "no";
}

/* ── the box ────────────────────────────────────────────────────────── */

static void test_full_screen(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, DATA "/guide.md"), 0, "open the file");
    ASSERT_EQ_INT(d.state, TUI_DIALOG_OPEN, "open");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "the path");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    char row[256];
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT(strstr(row, "guide.md") != NULL, "the title bar: the file's name");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 0, 0), PTY_BG_BLUE, "the title bar in the header role");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 0, 79), PTY_BG_BLUE, "over the whole row");
    ASSERT_EQ_STR(body_row(f.s, 1), "Guide", "the document under the title");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 0), PTY_FG_CYAN, "a heading in the accent colour");
    ASSERT(pty_screen_contains(f.s, "\xE2\x80\xA2 the first point"), "a list");
    ASSERT(pty_screen_contains(f.s, "\xE2\x94\x82 search"), "a table, drawn with lines");
    pty_row_text(f.s, 23, row, sizeof row);
    ASSERT(strstr(row, "/ search") != NULL, "the footer: the keys");
    ASSERT(strstr(row, "? help") != NULL, "the footer: the help key");
    ASSERT(strstr(row, "[1/") != NULL, "the footer: the position");
    int bar = pty_cell_attr(f.s, 23, 0) & PTY_ATTR_REVERSE || pty_cell_bg(f.s, 23, 0) != PTY_BG_DEFAULT;
    ASSERT(bar, "the footer is a bar");
    /* The code block lies below the first page: scroll to it. */
    int code = line_with(&d, "int main(void)");
    ASSERT(code > 20, "the code is further down");
    tui_mdview_scroll_to(tui_mddoc_view(&d), code);
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "    int main(void) {"), "the code, indented");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 4), PTY_FG_YELLOW, "code in the hint colour");
    fx_close(&f);
    tui_mddoc_free(&d);
    tui_mddoc_free(&d);                       /* twice is safe */
}

static void test_scroll_keys(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "Guide", DATA "/guide.md"), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    tui_mdview *mv = tui_mddoc_view(&d);
    int lines = tui_mdview_lines(mv);
    ASSERT(lines > 30, "longer than a page");
    press(&d, 'j');
    ASSERT_EQ_INT(tui_mdview_top(mv), 1, "j: a line");
    press_key(&d, TUI_KEY_DOWN, 0);
    ASSERT_EQ_INT(tui_mdview_top(mv), 2, "Down: a line");
    press(&d, 'k');
    ASSERT_EQ_INT(tui_mdview_top(mv), 1, "k: a line up");
    press_key(&d, TUI_KEY_PGDN, 0);
    ASSERT_EQ_INT(tui_mdview_top(mv), 1 + 20, "PgDn: a page with two lines of overlap");
    press(&d, 'G');
    ASSERT_EQ_INT(tui_mdview_top(mv), lines - 22, "G: the end");
    press(&d, 'g');
    ASSERT_EQ_INT(tui_mdview_top(mv), 0, "g: the top");
    press_key(&d, TUI_KEY_END, 0);
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "The last line of the appendix."), "the end shows");
    char row[256];
    pty_row_text(f.s, 23, row, sizeof row);
    char want[32];
    snprintf(want, sizeof want, "[%d/%d]", lines - 21, lines);
    ASSERT(strstr(row, want) != NULL, "the position follows");
    ASSERT_EQ_INT(press(&d, 'x'), TUI_DIALOG_OPEN, "an unbound key changes nothing");
    ASSERT_EQ_INT(tui_mdview_top(mv), lines - 22, "nothing moved");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_search(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "Guide", DATA "/guide.md"), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    tui_mdview *mv = tui_mddoc_view(&d);
    int first = line_with(&d, "The zephyr word"), second = line_with(&d, "Another zephyr");
    ASSERT(first > 22 && second > first, "both matches lie below the first page");
    press(&d, '/');
    type(&d, "ZEPHYR");
    fx_draw(&f, &d);
    char row[256];
    pty_row_text(f.s, 23, row, sizeof row);
    ASSERT(strstr(row, "/ZEPHYR") != NULL, "the search line in the footer");
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_INT(tui_mdview_top(mv), first, "Enter jumps to the first match, either case");
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "", "no notice");
    fx_draw(&f, &d);
    int c = col_of(f.s, 1, "zephyr");
    ASSERT(c >= 0, "the match shows on the first row");
    ASSERT_EQ_INT(unlike(f.s, 1, c, c - 1), 1, "the current match in the selection");
    ASSERT_EQ_INT(unlike(f.s, 1, c + 5, c - 1), 1, "to its last letter");
    ASSERT_EQ_INT(unlike(f.s, 1, c + 6, c - 1), 0, "and no further");
    int c2 = col_of(f.s, 1 + second - first, "zephyr");
    ASSERT(c2 >= 0, "the other match shows too");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1 + second - first, c2), PTY_FG_CYAN, "another match in the accent");
    ASSERT_CELL_ATTR(f.s, 1 + second - first, c2, PTY_ATTR_UNDERLINE);
    press(&d, 'n');
    ASSERT_EQ_INT(tui_mdview_top(mv), first, "n: the next match shows already, no scroll");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(unlike(f.s, 1 + second - first, c2, c2 - 1), 1, "n: it is current");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1 + second - first, c2) == PTY_FG_CYAN &&
                  (pty_cell_attr(f.s, 1 + second - first, c2) & PTY_ATTR_UNDERLINE), 0,
                  "drawn in the selection, not the accent");
    press(&d, 'n');
    ASSERT_EQ_INT(tui_mdview_top(mv), first, "n wraps to the first match");
    press(&d, 'g');
    press(&d, 'N');
    ASSERT_EQ_INT(tui_mdview_top(mv), second, "N from the first wraps back to the last match");
    press(&d, 'c');
    fx_draw(&f, &d);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "", "c clears quietly");
    press(&d, 'n');
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No search: / starts one", "n without a search");
    fx_draw(&f, &d);
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT(strstr(row, "No search: / starts one") != NULL, "the notice in the title bar");
    press(&d, 'j');
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "", "the next key clears it");
    press(&d, '/');
    type(&d, "nowhere");
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "Not found: nowhere", "a word that is not there");
    press(&d, '/');
    type(&d, "x");
    press_key(&d, TUI_KEY_ESC, 0);
    ASSERT_EQ_INT(d.state, TUI_DIALOG_OPEN, "Esc leaves the search line, not the box");
    press(&d, '/');
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "", "an empty search clears it");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_contents(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "Guide", DATA "/guide.md"), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    press(&d, 'o');
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Contents"), "the contents");
    ASSERT(pty_screen_contains(f.s, "Guide"), "the first heading");
    ASSERT(pty_screen_contains(f.s, "  Links"), "a second level, indented");
    ASSERT(pty_screen_contains(f.s, "    Deep"), "a third level, indented more");
    /* Guide, Lists, Table, Code, Links: the fifth heading. */
    for (int i = 0; i < 4; i++) press(&d, 'j');
    press_key(&d, TUI_KEY_ENTER, 0);
    tui_mdview *mv = tui_mddoc_view(&d);
    int links = line_with(&d, "\x05Links");
    ASSERT(links > 0, "the heading");
    ASSERT_EQ_INT(tui_mdview_top(mv), links, "Enter jumps to the section");
    fx_draw(&f, &d);
    ASSERT_EQ_STR(body_row(f.s, 1), "Links", "the section on top");
    ASSERT(!pty_screen_contains(f.s, "Contents"), "the contents closed");
    press(&d, 'o');
    fx_draw(&f, &d);
    press_key(&d, TUI_KEY_ESC, 0);
    ASSERT_EQ_INT(d.state, TUI_DIALOG_OPEN, "Esc closes the contents only");
    ASSERT_EQ_INT(tui_mdview_top(mv), links, "and stays");
    fx_close(&f);
    tui_mddoc_free(&d);

    ASSERT_EQ_INT(tui_mddoc_open(&d, "Plain", "no heading here"), 0, "a text without headings");
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    press(&d, 'o');
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No headings in this document", "says so");
    press(&d, '\t');
    press_key(&d, TUI_KEY_TAB, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No link in this document", "Tab: no link");
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No link selected: Tab selects one", "Enter: none selected");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_links(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "Guide", DATA "/guide.md"), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &d);
    tui_mdview *mv = tui_mddoc_view(&d);
    int at = line_with(&d, "Read the other file");
    press(&d, 'j');
    press(&d, 'j');
    press_key(&d, TUI_KEY_TAB, 0);
    ASSERT_EQ_INT(tui_mdview_top(mv), at, "Tab selects the first link and scrolls to it");
    fx_draw(&f, &d);
    int c = col_of(f.s, 1, "the other file (other.md)");
    ASSERT(c >= 0, "the link on the first row");
    ASSERT_EQ_INT(unlike(f.s, 1, c, c - 2), 1, "selected: the selection colours");
    ASSERT_EQ_INT(unlike(f.s, 1, c - 1, c - 2), 0, "only the link");

    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/other.md"), "yes", "Enter opens the other file");
    fx_draw(&f, &d);
    char row[256];
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT(strstr(row, "Guide \xC2\xB7 other.md") != NULL, "the title names the file");
    ASSERT_EQ_STR(body_row(f.s, 1), "Other", "from its top");
    press_key(&d, TUI_KEY_BACKSPACE, 0);
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "Backspace goes back");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(tui_mdview_top(mv), at, "at the line it was left at");

    /* The second link: other.md#details. */
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_ENTER, 0);
    fx_draw(&f, &d);
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/other.md"), "yes", "the other file");
    ASSERT_EQ_STR(body_row(f.s, 1), "Details", "at its section");
    /* Its link back to the guide: a third document on the stack. */
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_ENTER, 0);
    fx_draw(&f, &d);
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "the guide again, on top");
    press(&d, 'q');
    press_key(&d, TUI_KEY_LEFT, 0);
    fx_draw(&f, &d);
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "q and Left: back twice");
    ASSERT_EQ_INT(tui_mdview_top(mv), at, "where it was");

    /* The third link: #guide, within the document. */
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_INT(tui_mdview_top(mv), 0, "#guide: the top heading");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "the same file");

    /* Shift-Tab from the top goes backwards: the last link, missing.md. */
    fx_draw(&f, &d);
    press_key(&d, TUI_KEY_TAB, TUI_MOD_SHIFT);
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT(strstr(tui_mddoc_notice(&d), "Cannot open ") && strstr(tui_mddoc_notice(&d), "missing.md: No such file"),
           "a missing file says so, with the cause");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/guide.md"), "yes", "and stays");
    press_key(&d, TUI_KEY_TAB, TUI_MOD_SHIFT);
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "Not a Markdown file: image.png", "a picture");
    press_key(&d, TUI_KEY_TAB, TUI_MOD_SHIFT);
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "Not a local file: https://example.org", "a URL");
    fx_draw(&f, &d);
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT(strstr(row, "Not a local file") != NULL, "in the title bar");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, col_of(f.s, 0, "Not a local")), PTY_FG_RED, "in the error colour");

    /* Back from the first document closes the box. */
    ASSERT_EQ_INT(press_key(&d, TUI_KEY_ESC, 0), TUI_DIALOG_OK, "Esc on the first closes");
    ASSERT_EQ_INT(press(&d, 'j'), TUI_DIALOG_OK, "closed stays closed");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_anchor_missing_and_text_links(void) {
    char cwd[512];
    ASSERT(getcwd(cwd, sizeof cwd) != NULL, "cwd");
    ASSERT_EQ_INT(chdir(DATA), 0, "into the data");
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, "Text",
                                 "# Top\n\n[x](other.md#nowhere) and [y](#nothing) and "
                                 "`[no](a.md)` and \\[no](b.md)\n\n```\n[no](c.md)\n```\n"),
                  0, "a text document");
    ASSERT(tui_mddoc_path(&d) == NULL, "no path");
    Fx f;
    ASSERT(fx_open(&f, 12, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No section #nothing", "an anchor that is not there");
    press_key(&d, TUI_KEY_TAB, 0);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "", "Tab wraps: only two links, none in code");
    press_key(&d, TUI_KEY_ENTER, 0);
    ASSERT_EQ_STR(tui_mddoc_path(&d), "other.md", "relative to the current directory");
    fx_draw(&f, &d);
    ASSERT_EQ_STR(tui_mddoc_notice(&d), "No section #nowhere", "the anchor of the new file");
    ASSERT_EQ_INT(tui_mdview_top(tui_mddoc_view(&d)), 0, "from the top");
    ASSERT_EQ_INT(chdir(cwd), 0, "back");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_help(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, "Text", "# A\n\ntext"), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 30, 90) == 0, "fixtures");
    fx_draw(&f, &d);
    press(&d, '?');
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Document help"), "the help page");
    ASSERT(pty_screen_contains(f.s, "Press d: what this view is"), "reminds of d");
    ASSERT(pty_screen_contains(f.s, "the contents: jump to a section"), "the keys of the box");
    ASSERT(pty_screen_contains(f.s, "quit"), "the keys of every view");
    press(&d, 'd');
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Document view"), "the description");
    ASSERT(pty_screen_contains(f.s, "A Markdown document"), "its statement");
    ASSERT_EQ_INT(press_key(&d, TUI_KEY_ESC, 0), TUI_DIALOG_OPEN, "Esc closes the description and the page");
    fx_draw(&f, &d);
    ASSERT(!pty_screen_contains(f.s, "Document"), "both gone");
    ASSERT_EQ_INT(press_key(&d, TUI_KEY_ESC, 0), TUI_DIALOG_OK, "the next Esc closes the box");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_dialog_mode(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, "Notes", "# Notes\n\nSome text."), 0, "open");
    tui_mddoc_set_dialog(&d, 1);
    Fx f;
    ASSERT(fx_open(&f, 20, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    char row[256];
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT_EQ_STR(row, "", "a margin of one row");
    ASSERT(col_of(f.s, 1, "Notes") > 1, "the title in the frame");
    ASSERT_CELL_TEXT(f.s, 1, 1, "\xE2\x94\x8C");
    pty_row_text(f.s, 2, row, sizeof row);
    ASSERT(strstr(row, "Notes") != NULL, "the document inside");
    ASSERT_EQ_INT(col_of(f.s, 2, "Notes"), 2, "inside the frame");
    pty_row_text(f.s, 17, row, sizeof row);
    ASSERT(strstr(row, "/ search") != NULL, "the footer on the last inner row");
    press(&d, 'n');
    fx_draw(&f, &d);
    pty_row_text(f.s, 18, row, sizeof row);
    ASSERT(strstr(row, "No search") != NULL, "the notice on the lower frame");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 18, col_of(f.s, 18, "No search")), PTY_FG_RED, "in the error colour");
    tui_mddoc_set_dialog(&d, 0);
    fx_draw(&f, &d);
    pty_row_text(f.s, 0, row, sizeof row);
    ASSERT(strstr(row, "Notes") != NULL, "full screen again");
    fx_close(&f);
    /* Too small a canvas draws nothing. */
    ASSERT(fx_open(&f, 2, 10) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_screen_contains(f.s, "Notes"), 0, "nothing on two rows");
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_quit_and_events(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, NULL, NULL), 0, "an empty document, no title");
    tui_event ctrlc = key('c');
    ctrlc.mods = TUI_MOD_CTRL;
    press(&d, '?');
    ASSERT_EQ_INT(tui_mddoc_handle(&d, &ctrlc), TUI_DIALOG_CANCELLED, "ctrl-c quits, from the help too");
    tui_mddoc_free(&d);
    ASSERT_EQ_INT(tui_mddoc_open(&d, "T", "x"), 0, "open");
    press(&d, '/');
    ASSERT_EQ_INT(tui_mddoc_handle(&d, &ctrlc), TUI_DIALOG_CANCELLED, "and from the search line");
    tui_mddoc_free(&d);
    ASSERT_EQ_INT(tui_mddoc_open(&d, "T", "x"), 0, "open");
    tui_event rs;
    memset(&rs, 0, sizeof rs);
    rs.type = TUI_EV_RESIZE;
    ASSERT_EQ_INT(tui_mddoc_handle(&d, &rs), TUI_DIALOG_OPEN, "a resize changes nothing");
    tui_event paste;
    memset(&paste, 0, sizeof paste);
    paste.type = TUI_EV_PASTE;
    paste.paste = "q";
    paste.paste_len = 1;
    ASSERT_EQ_INT(tui_mddoc_handle(&d, &paste), TUI_DIALOG_OPEN, "a paste is no key");
    ASSERT_EQ_INT(tui_mddoc_handle(&d, NULL), TUI_DIALOG_CANCELLED, "no event");
    ASSERT_EQ_INT(press(&d, 'q'), TUI_DIALOG_OK, "q on the first closes");
    tui_mddoc_free(&d);
}

static void test_arguments(void) {
    tui_mddoc d;
    errno = 0;
    ASSERT_EQ_INT(tui_mddoc_open(NULL, "t", "x"), -1, "no box");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_mddoc_open_file(NULL, "t", DATA "/guide.md"), -1, "no box");
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "t", NULL), -1, "no path");
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "t", ""), -1, "an empty path");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "t", DATA "/none.md"), -1, "a missing file");
    ASSERT_EQ_INT(errno, ENOENT, "ENOENT");
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "t", DATA), -1, "a directory");
    ASSERT_EQ_INT(errno, EISDIR, "EISDIR");
    /* Over 16 MiB: a sparse file. */
    const char *big = TUIKIT_TEST_TMPDIR "/mddoc-big.md";
    int fd = open(big, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    ASSERT(fd >= 0, "the big file");
    ASSERT_EQ_INT(ftruncate(fd, (16 << 20) + 1), 0, "17 MiB");
    close(fd);
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "t", big), -1, "too big");
    ASSERT_EQ_INT(errno, EFBIG, "EFBIG");
    unlink(big);
    ASSERT(tui_mddoc_path(NULL) == NULL, "path of nothing");
    ASSERT(tui_mddoc_view(NULL) == NULL, "view of nothing");
    ASSERT_EQ_STR(tui_mddoc_notice(NULL), "", "notice of nothing");
    tui_event ev = key('j');
    ASSERT_EQ_INT(tui_mddoc_handle(NULL, &ev), TUI_DIALOG_CANCELLED, "handle nothing");
    tui_mddoc_set_dialog(NULL, 1);
    tui_screen *scr = tui_screen_new(5, 5);
    tui_mddoc_render(NULL, tui_canvas_of(scr));
    tui_screen_free(scr);
    tui_mddoc_free(NULL);
}

/* ── files that are not regular, links that leave the directory (TUI-167) ── */

static void put_file(const char *dir, const char *name, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "w");
    ASSERT(f != NULL, name);
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

/* Tab to the next link, Enter, and the notice it leaves. */
static const char *follow_next(tui_mddoc *d) {
    press_key(d, TUI_KEY_TAB, 0);
    press_key(d, TUI_KEY_ENTER, 0);
    return tui_mddoc_notice(d);
}

static void test_special_files_and_paths(void) {
    char dir[256], p[512];
    snprintf(dir, sizeof dir, TUIKIT_TEST_TMPDIR "/mddoc-special-%d", (int)getpid());
    ASSERT_EQ_INT(mkdir(dir, 0700), 0, "the scratch directory");
    snprintf(p, sizeof p, "%s/pipe.md", dir);
    ASSERT_EQ_INT(mkfifo(p, 0600), 0, "a FIFO named .md");
    snprintf(p, sizeof p, "%s/dev.md", dir);
    ASSERT_EQ_INT(symlink("/dev/null", p), 0, "a symlink to a character device");
    put_file(dir, "b.md", "# B\n\nThe other one.\n");
    snprintf(p, sizeof p, "%s/e.md", dir);
    ASSERT_EQ_INT(mkdir(p, 0700), 0, "a directory named .md");
    put_file(dir, "big.md", "");
    snprintf(p, sizeof p, "%s/big.md", dir);
    ASSERT_EQ_INT(truncate(p, (16 << 20) + 1), 0, "a file past 16 MiB");
    snprintf(p, sizeof p, "%s/c.md", dir);
    ASSERT_EQ_INT(symlink("b.md", p), 0, "a symlink to a regular file");
    put_file(dir, "a.md",
             "# A\n\n[p](pipe.md)\n\n[d](dev.md)\n\n[e](e.md)\n\n[big](big.md)\n\n[abs](/etc/passwd.md)\n\n"
             "[up](../../etc/x.md)\n\n[mid](sub/../b.md)\n\n[ok](c.md)\n");

    tui_mddoc d;
    snprintf(p, sizeof p, "%s/pipe.md", dir);
    errno = 0;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, p), -1, "a FIFO is not opened");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL for a FIFO");
    snprintf(p, sizeof p, "%s/dev.md", dir);
    errno = 0;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, p), -1, "a device is not opened");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL for a device");

    snprintf(p, sizeof p, "%s/a.md", dir);
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, "A", p), 0, "the document");
    Fx f;
    ASSERT(fx_open(&f, 24, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *n = follow_next(&d);
    ASSERT(strstr(n, "Cannot open ") && strstr(n, "/pipe.md: Invalid argument"), "a link to a FIFO: a notice, no wait");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/a.md"), "yes", "and stays");
    n = follow_next(&d);
    ASSERT(strstr(n, "Cannot open ") && strstr(n, "/dev.md: Invalid argument"), "a link to a device: a notice");
    ASSERT(strstr(follow_next(&d), "/e.md: Is a directory") != NULL, "a directory says so");
    ASSERT(strstr(follow_next(&d), "/big.md: File too large") != NULL, "a file past 16 MiB says so");
    ASSERT_EQ_STR(follow_next(&d), "Outside the document's directory: /etc/passwd.md", "absolute");
    ASSERT_EQ_STR(follow_next(&d), "Outside the document's directory: ../../etc/x.md", "../");
    ASSERT_EQ_STR(follow_next(&d), "Outside the document's directory: sub/../b.md", ".. inside");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/a.md"), "yes", "none of them opened");
    ASSERT_EQ_STR(follow_next(&d), "", "a symlink to a regular file opens");
    ASSERT_EQ_STR(ends(tui_mddoc_path(&d), "/c.md"), "yes", "the linked file");
    fx_draw(&f, &d);
    ASSERT_EQ_STR(body_row(f.s, 1), "B", "its text");
    fx_close(&f);
    tui_mddoc_free(&d);

    const char *names[] = {"pipe.md", "dev.md", "b.md", "c.md", "a.md", "big.md"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        ASSERT_EQ_INT(unlink(p), 0, names[i]);
    }
    snprintf(p, sizeof p, "%s/e.md", dir);
    ASSERT_EQ_INT(rmdir(p), 0, "e.md");
    ASSERT_EQ_INT(rmdir(dir), 0, "the scratch directory removed");
}

/* The decision of a link, from its target and the document's path alone (TUI-166). */
static void test_link_decision(void) {
    static const struct {
        const char *target, *doc;
        tui__link_kind kind;
        const char *reason, *path, *anchor;
    } cases[] = {
        { "#intro", "docs/a.md", TUI__LINK_SECTION, NULL, NULL, "intro" },
        { "#", "docs/a.md", TUI__LINK_SECTION, NULL, NULL, "" },
        { "b.md", "docs/a.md", TUI__LINK_FILE, NULL, "docs/b.md", NULL },
        { "sub/c.MD#part", "/abs/a.md", TUI__LINK_FILE, NULL, "/abs/sub/c.MD", "part" },
        { "b.md#", "a.md", TUI__LINK_FILE, NULL, "b.md", NULL },
        { "b.md", NULL, TUI__LINK_FILE, NULL, "b.md", NULL },
        { "https://example.org/x.md", "a.md", TUI__LINK_REFUSED, "Not a local file", NULL, NULL },
        { "mailto:x@example.org", "a.md", TUI__LINK_REFUSED, "Not a local file", NULL, NULL },
        { "image.png", "a.md", TUI__LINK_REFUSED, "Not a Markdown file", NULL, NULL },
        { ".md", "a.md", TUI__LINK_REFUSED, "Not a Markdown file", NULL, NULL },
        { "/etc/x.md", "a.md", TUI__LINK_REFUSED, "Outside the document's directory", NULL, NULL },
        { "sub/../b.md", "a.md", TUI__LINK_REFUSED, "Outside the document's directory", NULL, NULL },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        tui__link_action a;
        ASSERT_EQ_INT(tui__mddoc_link_action(cases[i].target, cases[i].doc, &a), 0, cases[i].target);
        ASSERT_EQ_INT(a.kind, cases[i].kind, cases[i].target);
        ASSERT_EQ_STR(a.reason ? a.reason : "-", cases[i].reason ? cases[i].reason : "-", cases[i].target);
        ASSERT_EQ_STR(a.path ? a.path : "-", cases[i].path ? cases[i].path : "-", cases[i].target);
        ASSERT_EQ_STR(a.anchor ? a.anchor : "-", cases[i].anchor ? cases[i].anchor : "-", cases[i].target);
        free(a.path);
    }
    tui__link_action a;
    fault_arm(F_MALLOC, 0, 1, ENOMEM);
    ASSERT_EQ_INT(tui__mddoc_link_action("b.md", "a.md", &a), -1, "no memory for the path");
    fault_reset();
}

/* ── failures ──────────────────────────────────────────────────────── */

/* Runs the whole tour once; with an armed fault it must survive. */
static int tour(void) {
    tui_mddoc d;
    if (tui_mddoc_open_file(&d, NULL, DATA "/guide.md") != 0) return -1;
    tui_screen *scr = tui_screen_new(24, 80);
    tui_canvas c = tui_canvas_of(scr);
    tui_mddoc_render(&d, c);
    press(&d, 'o');
    tui_mddoc_render(&d, c);
    press_key(&d, TUI_KEY_ESC, 0);
    press(&d, '?');
    press(&d, 'd');
    tui_mddoc_render(&d, c);
    press_key(&d, TUI_KEY_ESC, 0);
    press(&d, '/');
    type(&d, "zephyr");
    press_key(&d, TUI_KEY_ENTER, 0);
    tui_mddoc_render(&d, c);
    press(&d, 'g');
    tui_mddoc_render(&d, c);
    press_key(&d, TUI_KEY_TAB, 0);
    press_key(&d, TUI_KEY_ENTER, 0);
    tui_mddoc_render(&d, c);
    press_key(&d, TUI_KEY_BACKSPACE, 0);
    tui_mddoc_render(&d, c);
    tui_screen_free(scr);
    tui_mddoc_free(&d);
    return 0;
}

/* ── code spans in a style of their own (TUI-169) ───────────────────── */

static const tui__md_paint PAINT[] = {
    { "OK", TUI_ROLE_OK, 0 },
    { "a reference that is long enough to wrap", TUI_ROLE_TEXT, TUI_ATTR_DIM },
};

static void test_paint(void) {
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, "P", "Intro.\n\n`OK` and `KO` and `a reference that is long enough to wrap`"),
                  0, "open");
    tui__mddoc_paint(&d, PAINT, 2);
    Fx f;
    ASSERT(fx_open(&f, 10, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT_EQ_STR(body_row(f.s, 3), "OK and KO and a reference that", "the spans");
    ASSERT_EQ_STR(body_row(f.s, 4), "is long enough to wrap", "the wrapped one");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 0), PTY_FG_GREEN, "OK in the colour of its role");
    ASSERT_CELL_ATTR(f.s, 3, 0, PTY_ATTR_BOLD);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 7), PTY_FG_YELLOW, "another code span as any");
    ASSERT_CELL_ATTR(f.s, 3, 14, PTY_ATTR_DIM);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 14), PTY_FG_DEFAULT, "dim, in the text's colour");
    ASSERT_CELL_ATTR(f.s, 4, 0, PTY_ATTR_DIM);                    /* over the line break */
    ASSERT_CELL_ATTR(f.s, 4, 21, PTY_ATTR_DIM);
    /* The plain fallback draws no paint. */
    tui_mdview_set_plain(tui_mddoc_view(&d), 1);
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 0), PTY_FG_DEFAULT, "plain: the base colour");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 4, 0) & PTY_ATTR_DIM, 0, "plain: no attribute");
    tui_mdview_set_plain(tui_mddoc_view(&d), 0);
    /* An allocation that fails leaves a span as any code span. */
    for (int skip = 0; skip < 6; skip++) {
        tui__mddoc_paint(&d, PAINT, 2);
        fault_arm(F_REALLOC, skip, 1, ENOMEM);
        fx_draw(&f, &d);
        fault_reset();
    }
    ASSERT(pty_screen_contains(f.s, "OK and KO"), "still drawn");
    /* No list: nothing painted. */
    tui__mddoc_paint(&d, NULL, 2);
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 0), PTY_FG_YELLOW, "no paint: a code span");
    tui__mddoc_paint(&d, PAINT, 0);
    tui__mddoc_paint(NULL, PAINT, 2);
    fx_close(&f);
    tui_mddoc_free(&d);
}

static void test_failures(void) {
    int failed_open = 0, runs = 0;
    for (fault_fn fn = F_MALLOC; fn <= F_REALLOC; fn++) {
        for (int skip = 0; skip < 400; skip++) {
            fault_reset();
            fault_arm(fn, skip, 1, ENOMEM);
            int rc = tour();
            int calls = fault_calls(fn);
            fault_reset();
            runs++;
            if (rc != 0) failed_open++;
            if (calls <= skip) break;           /* the fault was never reached: done */
        }
    }
    ASSERT(runs > 50, "every allocation failed once");
    ASSERT(failed_open > 0, "some made the open fail");
    ASSERT_EQ_INT(tour(), 0, "works again");
    /* A read interrupted, a read that fails. */
    fault_arm(F_READ, 0, 1, EINTR);
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, DATA "/guide.md"), 0, "EINTR is retried");
    tui_mddoc_free(&d);
    fault_reset();
    fault_arm(F_READ, 0, 1, EIO);
    ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, DATA "/guide.md"), -1, "a read error");
    ASSERT_EQ_INT(errno, EIO, "EIO");
    fault_reset();
    /* The non-blocking flag cannot be read or cleared. */
    for (int skip = 0; skip < 2; skip++) {
        fault_arm(F_FCNTL, skip, 1, EBADF);
        ASSERT_EQ_INT(tui_mddoc_open_file(&d, NULL, DATA "/guide.md"), -1, "fcntl fails");
        ASSERT_EQ_INT(errno, EBADF, "EBADF");
        fault_reset();
    }
}

/* TUI-181: the scans of a big document grow with its size.  Quadratic, these
 * documents take minutes; the test has no clock, the hang limit is the bound. */
static char *repeat_text(const char *unit, size_t times) {
    size_t u = strlen(unit);
    char *s = malloc(u * times + 1);
    if (!s) return NULL;
    for (size_t i = 0; i < times; i++) memcpy(s + i * u, unit, u);
    s[u * times] = '\0';
    return s;
}

static void test_big_documents(void) {
    char a88[89];
    memset(a88, 'a', 88);
    a88[88] = '\0';
    char unit[200];
    snprintf(unit, sizeof unit, "| [%s](t) |\n", a88);
    char *links = repeat_text(unit, 8000);        /* about 0.8 MB */
    ASSERT(links != NULL, "memory");
    tui_mddoc d;
    ASSERT_EQ_INT(tui_mddoc_open(&d, NULL, links), 0, "a big table of cut links opens");
    Fx f;
    ASSERT_EQ_INT(fx_open(&f, 24, 80), 0, "fixture");
    fx_draw(&f, &d);
    fx_close(&f);
    tui_mddoc_free(&d);
    free(links);

    char *emph = repeat_text("*a ", 400000);      /* 1.2 MB, one paragraph */
    ASSERT(emph != NULL, "memory");
    tui_buf out;
    tui_buf_init(&out);
    ASSERT_EQ_INT(tui_md_render(emph, 80, 0, &out), 0, "unclosed emphasis renders");
    tui_buf_free(&out);
    free(emph);

    char *bold = repeat_text("**a ", 300000);    /* openers with no closing pair */
    ASSERT(bold != NULL, "memory");
    tui_buf_init(&out);
    ASSERT_EQ_INT(tui_md_render(bold, 80, 0, &out), 0, "unclosed bold renders");
    tui_buf_free(&out);
    free(bold);

    char *ticks = repeat_text("[`a ", 300000);    /* openers with no closer */
    ASSERT(ticks != NULL, "memory");
    tui_buf_init(&out);
    ASSERT_EQ_INT(tui_md_render(ticks, 80, 0, &out), 0, "unclosed code and bracket render");
    tui_buf_free(&out);
    free(ticks);
}

static const TestCase tests[] = {
    TEST_CASE(test_big_documents),
    TEST_CASE(test_full_screen),
    TEST_CASE(test_scroll_keys),
    TEST_CASE(test_search),
    TEST_CASE(test_contents),
    TEST_CASE(test_links),
    TEST_CASE(test_anchor_missing_and_text_links),
    TEST_CASE(test_help),
    TEST_CASE(test_dialog_mode),
    TEST_CASE(test_quit_and_events),
    TEST_CASE(test_arguments),
    TEST_CASE(test_special_files_and_paths),
    TEST_CASE(test_link_decision),
    TEST_CASE(test_paint),
    TEST_CASE(test_failures),
};

int main(int argc, char **argv) {
    return RUN_SUITE("mddoc", tests, 150);
}
