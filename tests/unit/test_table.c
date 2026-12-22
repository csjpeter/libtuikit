/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-13 */
/* Unit tests of tui_table: layout, cuts, header, selection, rows and plain text. */

/*
 * What the table draws is rendered, fed to libptytest's emulator and
 * compared cell by cell: the characters, and the colours and attributes of
 * the selection (policies/tui-interface-model.md).
 */

#include "test_helpers.h"
#include "tuikit/table.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int g_tests_run = 0;
int g_tests_failed = 0;

typedef struct {
    tui_screen *scr;
    tui_buf     buf;
    PtySession *s;
} Fx;

static int fx_open(Fx *f, int rows, int cols) {
    f->scr = tui_screen_new(rows, cols);
    tui_buf_init(&f->buf);
    f->s = pty_open(cols, rows);
    return (f->scr && f->s) ? 0 : -1;
}

static void fx_show(Fx *f) {
    tui_buf_reset(&f->buf);
    tui_screen_render(f->scr, &f->buf);
    pty_feed(f->s, f->buf.data, f->buf.len);
}

static void fx_close(Fx *f) {
    tui_screen_free(f->scr);
    tui_buf_free(&f->buf);
    if (f->s) pty_close(f->s);
}

/* ── The program's data ─────────────────────────────────────────────── */

typedef struct {
    const char *key, *title, *status;
    int         n;
    int         section;   /* a section row with this text in title */
    const char *mark;
    tui_style   rowst;
} Item;

static const Item g_items[] = {
    { "A-1", "Short",                         "NEW",  5,    0, NULL, { 0, 0, 0 } },
    { "A-2", "A title that is much too long to fit", "DONE", 1234, 0, NULL, { 0, 0, 0 } },
    { "",    "Group",                         "",     0,    1, NULL, { 0, 0, 0 } },
    { "A-4", "tail",                          "-",    7,    0, "*",  { 0, 0, 0 } },
};
#define NITEMS 4

static void model_row(void *ctx, int index, tui_table_row *r) {
    const Item *it = ctx;
    it += index;
    if (it->section) {
        tui_table_row_kind(r, TUI_ROW_SECTION);
        tui_table_row_text(r, it->title);
    }
    if (it->mark) tui_table_row_mark(r, it->mark, TUI_STYLE_ERROR);
    if (it->rowst.fg || it->rowst.bg || it->rowst.attrs) tui_table_row_style(r, it->rowst);
}

static void model_cell(void *ctx, int index, int col, tui_table_cell *c) {
    const Item *it = ctx;
    it += index;
    char num[16];
    switch (col) {
    case 0: tui_table_cell_put(c, it->key, TUI_STYLE_DEFAULT); break;
    case 1: tui_table_cell_put(c, it->title, TUI_STYLE_DEFAULT); break;
    case 2:
        snprintf(num, sizeof(num), "%d", it->n);
        tui_table_cell_put(c, num, TUI_STYLE_DEFAULT);
        break;
    default:
        tui_table_cell_put(c, it->status, tui_style_make(TUI_GREEN, TUI_COLOR_DEFAULT, 0));
        break;
    }
}

static const tui_table_col g_cols[] = {
    { "KEY",   6, 0, TUI_ALIGN_LEFT,  0,  0, 0 },
    { "TITLE", 8, 1, TUI_ALIGN_LEFT,  0,  0, 0 },
    { "N",     4, 0, TUI_ALIGN_RIGHT, 0,  0, 0 },
    { "ST",    5, 0, TUI_ALIGN_LEFT,  30, 0, 0 },
};

static void make_table(tui_table *t, int colors) {
    tui_table_model m = { model_row, model_cell, (void *)g_items };
    tui_table_init(t, g_cols, 4, &m);
    if (colors) tui_table_set_colors(t, colors);           /* 0: the one of tui_table_init() */
    tui_table_set_count(t, NITEMS);
}

/* The expected text of a row: the cells laid out as the 40-column table
 * does (gutter 2, KEY 6, TITLE 20, N 4, ST 5, one blank between). */
static void want(char *out, size_t sz, const char *gut, const char *k, const char *ti,
                 const char *n, const char *st) {
    snprintf(out, sz, "%-2s%-6s %-20s %4s %s", gut, k, ti, n, st);
    size_t l = strlen(out);
    while (l > 0 && out[l - 1] == ' ') out[--l] = '\0';
}

#define LEGEND_SEL_BG PTY_COLOR_IDX(17)

/* A row of the emulated screen as text. */
static const char *rowtext(PtySession *s, int row) {
    static char buf[512];
    return pty_row_text(s, row, buf, sizeof(buf));
}

/* ── Layout ─────────────────────────────────────────────────────────── */

static void test_table_widths(void) {
    tui_table t;
    make_table(&t, 256);
    int w[4];
    ASSERT_EQ_INT(tui_table_widths(&t, 40, w), 4, "all four columns");
    ASSERT_EQ_INT(w[0], 6, "fixed");
    ASSERT_EQ_INT(w[1], 20, "the flexible one takes what is left");
    ASSERT_EQ_INT(w[2], 4, "fixed right");
    ASSERT_EQ_INT(w[3], 5, "fixed last");
    ASSERT_EQ_INT(tui_table_widths(&t, 30, w), 4, "hide_below: 30 still shows it");
    ASSERT_EQ_INT(w[1], 10, "30 columns");
    ASSERT_EQ_INT(tui_table_widths(&t, 29, w), 3, "a column hides below its width");
    ASSERT_EQ_INT(w[3], 0, "hidden: width 0");
    ASSERT_EQ_INT(w[1], 15, "the others take its place");
    tui_table_widths(&t, 25, w);
    ASSERT_EQ_INT(w[1], 11, "25 columns");
    tui_table_widths(&t, 10, w);
    ASSERT_EQ_INT(w[1], 8, "narrow: the minimum, the canvas clips");
    ASSERT_EQ_INT(tui_table_widths(NULL, 40, w), 0, "NULL table");
    ASSERT_EQ_INT(tui_table_widths(&t, 40, NULL), 0, "NULL widths");

    /* Two flexible columns share by weight; the rounding goes to the last. */
    static const tui_table_col two[] = {
        { "A", 4, 3, TUI_ALIGN_LEFT, 0, 0, 0 },
        { "B", 4, 2, TUI_ALIGN_LEFT, 0, 0, 0 },
    };
    tui_table u;
    tui_table_init(&u, two, 2, NULL);
    int v[2];
    ASSERT_EQ_INT(tui_table_widths(&u, 40, v), 2, "two columns");
    ASSERT_EQ_INT(v[0], 21, "weight 3: 4 + 17");
    ASSERT_EQ_INT(v[1], 16, "weight 2: 4 + 11 + the rounding");
    ASSERT_EQ_INT(2 + v[0] + 1 + v[1], 40, "the whole width");
    /* A zero width is one cell. */
    static const tui_table_col zero[] = { { "Z", 0, 0, TUI_ALIGN_LEFT, 0, 0, 0 } };
    tui_table z;
    tui_table_init(&z, zero, 1, NULL);
    int zw[1];
    tui_table_widths(&z, 40, zw);
    ASSERT_EQ_INT(zw[0], 1, "width of at least one cell");
}

/* ── Fitting columns (TUI-137) ──────────────────────────────────────── */

static const char *g_fit_names[] = { "ab", "a-long-name-here", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "" };
static int g_fit_wide;  /* 1: the third row is the wide-character one only */

static void fit_row(void *ctx, int i, tui_table_row *r) {
    (void)ctx;
    if (i == 3) tui_table_row_kind(r, TUI_ROW_SECTION);
}

static void fit_cell(void *ctx, int i, int col, tui_table_cell *c) {
    (void)ctx;
    if (col == 0) tui_table_cell_put(c, g_fit_names[i], TUI_STYLE_DEFAULT);
    else if (col == 1) tui_table_cell_put(c, "a note of some length", TUI_STYLE_DEFAULT);
    else tui_table_cell_put(c, "run", TUI_STYLE_DEFAULT);
}

static void test_table_fit(void) {
    static const tui_table_col cols[] = {
        { "NAME", 4, 20, TUI_ALIGN_LEFT, 0, 0, TUI_COL_FIT },
        { "NOTE", 6, 1,  TUI_ALIGN_LEFT, 0, 0, 0 },
        { "ST",   2, 5,  TUI_ALIGN_LEFT, 50, 0, TUI_COL_FIT },
    };
    tui_table_model m = { fit_row, fit_cell, NULL };
    tui_table t;
    tui_table_init(&t, cols, 3, &m);
    tui_table_set_count(&t, 4);
    int w[3];
    (void)g_fit_wide;

    /* Roomy: the longest name (16) in full, the rest to the note. */
    ASSERT_EQ_INT(tui_table_widths(&t, 80, w), 3, "roomy: three columns");
    ASSERT_EQ_INT(w[0], 16, "roomy: the longest name in full");
    ASSERT_EQ_INT(w[2], 3, "roomy: the status as wide as 'run'");
    ASSERT_EQ_INT(w[1], 80 - 2 - 2 - 16 - 3, "roomy: the note takes the rest");

    /* Tight: the note gets what is left, the name stays whole. */
    tui_table_widths(&t, 55, w);
    ASSERT_EQ_INT(w[0], 16, "55: the name still whole");
    ASSERT_EQ_INT(w[1], 55 - 2 - 2 - 16 - 3, "55: the note is what is left");

    /* Very tight (status hidden below 50): the widest FIT column is cut,
     * never below its minimum; the note keeps its own minimum. */
    tui_table_widths(&t, 22, w);
    ASSERT_EQ_INT(w[1], 6, "22: the note at its minimum");
    ASSERT_EQ_INT(w[0], 22 - 2 - 1 - 6, "22: the name loses what is missing");
    tui_table_widths(&t, 12, w);
    ASSERT_EQ_INT(w[0], 4, "12: the name at its minimum");
    ASSERT_EQ_INT(w[1], 6, "12: the note at its minimum");

    /* Hidden below a width: the FIT column drops out and takes nothing. */
    ASSERT_EQ_INT(tui_table_widths(&t, 49, w), 2, "49: the status is hidden");
    ASSERT_EQ_INT(w[2], 0, "hidden: width 0");
    ASSERT_EQ_INT(w[0], 16, "hidden: the name unchanged");
    ASSERT_EQ_INT(w[1], 49 - 2 - 1 - 16, "hidden: the note takes its place");

    /* Wide characters are measured by display width (6 x 2 = 12), and the
     * maximum caps the column. */
    g_fit_names[1] = "x";
    tui_table_widths(&t, 80, w);
    ASSERT_EQ_INT(w[0], 12, "wide characters count two cells each");
    g_fit_names[1] = "a-long-name-here-and-then-some-more-text";
    tui_table_widths(&t, 120, w);
    ASSERT_EQ_INT(w[0], 20, "the maximum caps the column");
    g_fit_names[1] = "a-long-name-here";
    /* A row shorter than the minimum gives the minimum. */
    tui_table_set_count(&t, 1);
    tui_table_widths(&t, 80, w);
    ASSERT_EQ_INT(w[0], 4, "a short name: the minimum");
    tui_table_set_count(&t, 4);

    /* The picture: the name is whole beside the note. */
    Fx f;
    ASSERT_EQ_INT(fx_open(&f, 6, 60), 0, "fixture");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    char line[256];
    pty_row_text(f.s, 2, line, sizeof line);
    ASSERT_EQ_INT(strstr(line, "a-long-name-here a note") != NULL, 1, "the name whole, then the note");
    fx_close(&f);
    tui_table_free(&t);
}

/* ── The picture ────────────────────────────────────────────────────── */

static void test_table_render_256(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    tui_table_select(&t, 1);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 5, "the viewport is the canvas less the header");
    fx_show(&f);
    char r0[64], r1[64], r2[64], r4[64], sect[160];
    want(r0, sizeof(r0), "", "KEY", "TITLE", "N", "ST");
    want(r1, sizeof(r1), "", "A-1", "Short", "5", "NEW");
    /* The title is 20 cells: 19 characters and the ellipsis. */
    snprintf(r2, sizeof(r2), "> A-2    A title that is muc\xE2\x80\xA6 1234 DONE");
    snprintf(sect, sizeof(sect), "  Group ");
    for (int i = 8; i < 40; i++) strcat(sect, "\xE2\x94\x80");
    want(r4, sizeof(r4), " *", "A-4", "tail", "7", "-");
    const char *const expect[] = { r0, r1, r2, sect, r4, "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);

    /* Header: bold, no background.  Selected row: dark blue 17 all along,
     * white text, ">" in bold; the others untouched. */
    ASSERT_EQ_INT(pty_cell_attr(f.s, 0, 2) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "header bold");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 0, 2), 0, "header: no background");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 0), ">", "the cursor glyph");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 0) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "'>' bold");
    for (int col = 0; col < 40; col++) {
        char what[48];
        snprintf(what, sizeof(what), "selected row, column %d: background", col);
        ASSERT_EQ_INT(pty_cell_bg(f.s, 2, col), LEGEND_SEL_BG, what);
    }
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 2), 97, "text without a colour: bright white");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 35), 92, "green kept as its bright variant");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 35) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "and bold");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 2), 0, "an unselected row has no background");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 35), 32, "its green is plain green");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 2), 0, "and its text the default colour");
    /* The mark is shown beside the cursor and keeps its own colour. */
    ASSERT_EQ_STR(pty_cell_text(f.s, 4, 1), "*", "mark");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 4, 1), 31, "mark in the error colour");

    /* The same row with the cursor on it: ">" and the mark side by side. */
    tui_table_select(&t, 3);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(pty_cell_text(f.s, 4, 0), ">", "cursor on the marked row");
    ASSERT_EQ_STR(pty_cell_text(f.s, 4, 1), "*", "the mark survives the selection");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 4, 1), 91, "red as its bright variant");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 4, 1), LEGEND_SEL_BG, "on the selection");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 5), 0, "the row left has none");
    fx_close(&f);
}

static void test_table_render_colour_depths(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 16);
    ASSERT_EQ_INT(t.colors, 16, "16");
    tui_table_select(&t, 1);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 10), 44, "16 colours: blue");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 35), 92, "bright green");

    tui_table_set_colors(&t, 8);
    ASSERT_EQ_INT(t.colors, 8, "8");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 10), 0, "8 colours: no background");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 0), ">", "the cursor glyph carries it");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 10) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "and bold");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 35), 32, "colours as they are");

    fx_close(&f);
}

typedef struct { tui_style st[4]; } Styles;

static void styles_cell(void *ctx, int index, int col, tui_table_cell *c) {
    (void)index;
    const Styles *s = ctx;
    static const char *const txt[] = { "k", "b", "i", "r" };
    tui_table_cell_put(c, txt[col], s->st[col]);
}

static void test_table_selection_colour_mapping(void) {
    Fx f;
    ASSERT(fx_open(&f, 3, 20) == 0, "fixtures");
    Styles s = { {
        tui_style_make(TUI_BLACK, TUI_COLOR_DEFAULT, 0),
        tui_style_make(TUI_BRIGHT_CYAN, TUI_COLOR_DEFAULT, 0),
        tui_style_make(TUI_COLOR_256(208), TUI_COLOR_DEFAULT, 0),
        tui_style_make(TUI_WHITE, TUI_RED, 0),
    } };
    static const tui_table_col cols[] = {
        { NULL, 2, 0, TUI_ALIGN_LEFT, 0, 0, 0 }, { NULL, 2, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
        { NULL, 2, 0, TUI_ALIGN_LEFT, 0, 0, 0 }, { NULL, 2, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
    };
    tui_table_model m = { NULL, styles_cell, &s };
    tui_table t;
    tui_table_init(&t, cols, 4, &m);
    tui_table_set_colors(&t, 256);
    tui_table_set_count(&t, 1);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(t.lv.rows_visible, 3, "no titles: no header row");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, 2), 37, "black becomes white");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, 5), 96, "a bright colour stays");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, 8), PTY_COLOR_IDX(208), "a 256 colour stays");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 0, 11), 41, "a cell's own background stays");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, 11), 37, "with its text colour");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 0, 2), LEGEND_SEL_BG, "the others on the selection");
    fx_close(&f);
}

/* ── Cuts, alignment, prefix, header markers ────────────────────────── */

typedef struct { const char *prefix, *body; } PB;

static void pb_cell(void *ctx, int index, int col, tui_table_cell *c) {
    const PB *p = ctx;
    (void)index; (void)col;
    if (p->prefix) tui_table_cell_prefix(c, p->prefix, TUI_STYLE_DEFAULT);
    tui_table_cell_put(c, p->body, TUI_STYLE_DEFAULT);
}

static void one_cell(const char *prefix, const char *body, int width, tui_align al,
                     unsigned flags, const char *title, int sort, char *rowout, size_t sz,
                     char *plain, size_t plainsz) {
    Fx f;
    tui_table_col col = { title, width, 0, al, 0, sort, flags };
    PB pb = { prefix, body };
    tui_table_model m = { NULL, pb_cell, &pb };
    tui_table t;
    tui_table_init(&t, &col, 1, &m);
    tui_table_set_colors(&t, 8);
    tui_table_set_count(&t, 1);
    rowout[0] = '\0';
    if (fx_open(&f, 3, width + 2) != 0) return;
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    snprintf(rowout, sz, "%s", rowtext(f.s, 0));
    if (plain) tui_table_format_row(&t, width + 2, 0, plain, plainsz);
    fx_close(&f);
}

static void test_table_cuts_and_alignment(void) {
    char row[128], plain[128];
    one_cell(NULL, "abcdefghijklmnop", 8, TUI_ALIGN_LEFT, 0, NULL, 0, row, sizeof(row),
             plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> abcdefg\xE2\x80\xA6", "cut at the end");
    ASSERT_EQ_STR(plain, "abcdefg\xE2\x80\xA6", "the same in plain text");

    one_cell(NULL, "someone@example.org", 10, TUI_ALIGN_LEFT, TUI_COL_CUT_START, NULL, 0, row,
             sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE2\x80\xA6" "ample.org", "TUI_COL_CUT_START keeps the tail");
    ASSERT_EQ_STR(plain, "\xE2\x80\xA6" "ample.org", "plain, the tail");

    /* A prefix is never cut; the body is. */
    one_cell("\xE2\x94\x82 \xE2\x94\x94 ", "abcdefghij", 10, TUI_ALIGN_LEFT, 0, NULL, 0, row,
             sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE2\x94\x82 \xE2\x94\x94 abcde\xE2\x80\xA6", "the prefix stays");
    ASSERT_EQ_STR(plain, "\xE2\x94\x82 \xE2\x94\x94 abcde\xE2\x80\xA6", "plain: the prefix stays");
    one_cell("\xE2\x94\x82 \xE2\x94\x94 ", "abcdefghij", 3, TUI_ALIGN_LEFT, 0, NULL, 0, row,
             sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE2\x94\x82 \xE2\x94\x94", "a prefix wider than the cell is clipped");
    ASSERT_EQ_STR(plain, "\xE2\x94\x82 \xE2\x94\x94", "plain: clipped");
    one_cell("\xE2\x94\x82 ", "abc", 8, TUI_ALIGN_LEFT, TUI_COL_CUT_START, NULL, 0, row,
             sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE2\x94\x82 abc", "a short cell with a prefix is whole");
    one_cell("\xE2\x94\x82 ", "abcdefghij", 8, TUI_ALIGN_LEFT, TUI_COL_CUT_START, NULL, 0, row,
             sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE2\x94\x82 \xE2\x80\xA6" "fghij", "prefix, then the tail");
    ASSERT_EQ_STR(plain, "\xE2\x94\x82 \xE2\x80\xA6" "fghij", "plain: prefix, then the tail");

    /* Wide characters are cut whole. */
    one_cell(NULL, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE6\x97\xA5\xE6\x9C\xAC", 6,
             TUI_ALIGN_LEFT, 0, NULL, 0, row, sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, "> \xE6\x97\xA5\xE6\x9C\xAC\xE2\x80\xA6", "a wide character is not split");
    ASSERT_EQ_STR(plain, "\xE6\x97\xA5\xE6\x9C\xAC\xE2\x80\xA6", "plain: the last column is not padded");

    one_cell(NULL, "12", 6, TUI_ALIGN_RIGHT, 0, NULL, 0, row, sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, ">     12", "right aligned");
    ASSERT_EQ_STR(plain, "    12", "plain, right aligned");
    one_cell(NULL, "ab", 6, TUI_ALIGN_CENTER, 0, NULL, 0, row, sizeof(row), plain, sizeof(plain));
    ASSERT_EQ_STR(row, ">   ab", "centred");
    ASSERT_EQ_STR(plain, "  ab", "plain, centred; the last column has no padding");

    /* The header: a sort marker at the column's right edge, the title cut
     * before it. */
    one_cell(NULL, "x", 8, TUI_ALIGN_LEFT, 0, "UPDATED", 1, row, sizeof(row), NULL, 0);
    ASSERT_EQ_STR(row, "  UPDAT\xE2\x80\xA6 \xE2\x96\xB2", "ascending marker, title cut for it");
    one_cell(NULL, "x", 8, TUI_ALIGN_RIGHT, 0, "N", -1, row, sizeof(row), NULL, 0);
    ASSERT_EQ_STR(row, "       N \xE2\x96\xBC", "descending marker, right-aligned title beside it");
}

static void test_table_header_and_ruler(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    t.flags = TUI_TABLE_RULER;
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 4, "header and ruler take two rows");
    fx_show(&f);
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 2), "\xE2\x95\x90", "ruler under the first column");
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 7), "\xE2\x95\x90", "...to its end");
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 8), " ", "a blank between the columns");
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 39), "\xE2\x95\x90", "the last column");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 2), "A", "rows follow the ruler");

    t.flags = TUI_TABLE_NO_HEADER;
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 6, "no header");
    fx_show(&f);
    ASSERT_EQ_STR(pty_cell_text(f.s, 0, 2), "A", "the first row on top");
    tui_table_render_header(&t, tui_canvas_of(f.scr));
    tui_table_render_header(NULL, tui_canvas_of(f.scr));
    fx_close(&f);
}

/* ── Rows ───────────────────────────────────────────────────────────── */

static void test_table_row_style_and_sections(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    static Item items[] = {
        { "R-1", "red row", "OK", 1, 0, NULL, { 0, 0, 0 } },
        { "",    "",        "",   0, 1, NULL, { 0, 0, 0 } },
        { "R-3", "dim row", "OK", 3, 0, NULL, { 0, 0, 0 } },
        { "",    "Tail",    "",   0, 1, NULL, { 0, 0, 0 } },
    };
    items[0].rowst = tui_style_make(TUI_RED, TUI_COLOR_DEFAULT, TUI_ATTR_BOLD);
    items[2].rowst = tui_style_make(TUI_COLOR_DEFAULT, TUI_COLOR_256(236), TUI_ATTR_DIM);
    tui_table_model m = { model_row, model_cell, items };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_colors(&t, 256);
    tui_table_set_count(&t, 4);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    /* Row 0 is the selected one: its row colour is kept, as the bright
     * variant, on the selection. */
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 3), 91, "selected: red as bright red");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 3), LEGEND_SEL_BG, "selected background");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 1, 3) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "bold");
    /* An empty section is a rule alone, from the gutter on. */
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 2), "\xE2\x94\x80", "rule alone");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 2) & PTY_ATTR_DIM, PTY_ATTR_DIM, "sections are dim");
    /* A row's own background reaches the whole row. */
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 39), PTY_COLOR_IDX(236), "row background");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 3, 5) & PTY_ATTR_DIM, PTY_ATTR_DIM, "row dim");
    /* Selected, a row's own background gives way to the selection's, and
     * the row it left shows its own colour. */
    tui_table_select(&t, 2);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 39), LEGEND_SEL_BG, "selected: the selection's background");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 1, 3), 31, "unselected: plain red");
    fx_close(&f);
}

static void key(tui_event *ev, tui_key k) {
    memset(ev, 0, sizeof(*ev));
    ev->type = TUI_EV_KEY;
    ev->key = k;
}

static void test_table_heading_stays_above_first_row(void) {
    static const Item items[] = {
        { "",  "head", "", 0, 1, NULL, { 0, 0, 0 } },   /* 0 section */
        { "a", "a", "", 1, 0, NULL, { 0, 0, 0 } },
        { "b", "b", "", 2, 0, NULL, { 0, 0, 0 } },
        { "c", "c", "", 3, 0, NULL, { 0, 0, 0 } },
        { "d", "d", "", 4, 0, NULL, { 0, 0, 0 } },
        { "e", "e", "", 5, 0, NULL, { 0, 0, 0 } },
        { "f", "f", "", 6, 0, NULL, { 0, 0, 0 } },
    };
    tui_table_model m = { model_row, model_cell, (void *)items };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_count(&t, 7);
    tui_listview_set_viewport(&t.lv, 3);
    tui_table_select(&t, 6);
    ASSERT_EQ_INT(t.lv.scroll_top, 4, "scrolled down");
    tui_table_select(&t, 0);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "settled on the first data row");
    ASSERT_EQ_INT(t.lv.scroll_top, 0, "select: the heading is on the screen");
    tui_table_select(&t, 6);
    tui_event ev;
    key(&ev, TUI_KEY_UP);
    for (int i = 0; i < 5; i++) tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "Up reached the first data row");
    ASSERT_EQ_INT(t.lv.scroll_top, 0, "Up: the heading is on the screen");
}

static void test_table_navigation_skips_sections(void) {
    static const Item items[] = {
        { "",  "head", "", 0, 1, NULL, { 0, 0, 0 } },   /* 0 section */
        { "a", "a", "", 1, 0, NULL, { 0, 0, 0 } },      /* 1 */
        { "b", "b", "", 2, 0, NULL, { 0, 0, 0 } },      /* 2 */
        { "",  "mid", "", 0, 1, NULL, { 0, 0, 0 } },    /* 3 section */
        { "",  "mid2", "", 0, 1, NULL, { 0, 0, 0 } },   /* 4 section */
        { "c", "c", "", 3, 0, NULL, { 0, 0, 0 } },      /* 5 */
        { "",  "end", "", 0, 1, NULL, { 0, 0, 0 } },    /* 6 section */
    };
    tui_table_model m = { model_row, model_cell, (void *)items };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_count(&t, 7);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "the first data row is selected");
    tui_event ev;
    key(&ev, TUI_KEY_DOWN);
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 1, "handled");
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "down");
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "down passes the sections");
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "nothing selectable below: stays");
    key(&ev, TUI_KEY_UP);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "up passes the sections");
    tui_table_handle(&t, &ev);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "up stops at the first data row");
    key(&ev, TUI_KEY_END);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "End: the last data row");
    key(&ev, TUI_KEY_HOME);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "Home: the first data row");
    tui_listview_set_viewport(&t.lv, 4);   /* a page is 2 rows (rows - 2) */
    key(&ev, TUI_KEY_PGDN);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "PgDn lands on a data row");
    key(&ev, TUI_KEY_PGUP);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "PgUp: a page up, then the nearest data row");
    key(&ev, TUI_KEY_PGUP);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "PgUp at the top");
    /* The workspace's letters work as for the list view. */
    memset(&ev, 0, sizeof(ev));
    ev.type = TUI_EV_KEY;
    ev.key = TUI_KEY_CHAR;
    ev.cp = 'j';
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 1, "j");
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "j: down");
    ev.cp = 'x';
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 0, "other keys are the program's");
    ASSERT_EQ_INT(tui_table_handle(&t, NULL), 0, "NULL event");
    ASSERT_EQ_INT(tui_table_handle(NULL, &ev), 0, "NULL table");

    /* select() passes over a section row: below it going down, above it
     * going up. */
    tui_table_select(&t, 3);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "select a section: the row below");
    tui_table_select(&t, 4);
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "from below a section, up: the row above");
    tui_table_select(&t, 3);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "from above it, down: the row below");
    tui_table_select(&t, 1);
    tui_table_select(&t, 0);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "above: the nearest below the head");
    tui_table_select(&t, 99);
    ASSERT_EQ_INT(tui_table_selected(&t), 5, "clamped, then settled");
    tui_table_select(&t, -3);
    ASSERT_EQ_INT(tui_table_selected(&t), 1, "negative: the first data row");

    /* A shrunk list: the selection settles on a data row. */
    tui_table_select(&t, 5);
    tui_table_set_count(&t, 5);
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "a shrunk list settles upward");
    /* Only section rows: nothing is selected, nothing is moved. */
    static const Item heads[] = {
        { "", "x", "", 0, 1, NULL, { 0, 0, 0 } }, { "", "y", "", 0, 1, NULL, { 0, 0, 0 } },
    };
    tui_table_model hm = { model_row, model_cell, (void *)heads };
    tui_table h;
    tui_table_init(&h, g_cols, 4, &hm);
    tui_table_set_count(&h, 2);
    ASSERT_EQ_INT(tui_table_selected(&h), -1, "no data row, no selection");
    key(&ev, TUI_KEY_DOWN);
    ASSERT_EQ_INT(tui_table_handle(&h, &ev), 1, "keys are still handled");
    ASSERT_EQ_INT(tui_table_selected(&h), -1, "and select nothing");
    tui_table_select(&h, 1);
    ASSERT_EQ_INT(tui_table_selected(&h), -1, "select finds nothing");
    /* An empty table. */
    tui_table_set_count(&h, 0);
    tui_table_select(&h, 0);
    ASSERT_EQ_INT(tui_table_handle(&h, &ev), 1, "empty: handled");
    ASSERT_EQ_INT(tui_table_selected(&h), -1, "empty: none");
    ASSERT_EQ_INT(tui_table_selected(NULL), -1, "NULL");
    tui_table_select(NULL, 1);
    tui_table_set_count(NULL, 1);
    tui_table_set_total(NULL, 1);
    tui_table_set_message(NULL, "x", TUI_STYLE_DEFAULT);
    tui_table_set_colors(NULL, 8);
    tui_table_init(NULL, g_cols, 4, &m);
}

/* ── Counters, message, single row ──────────────────────────────────── */

static void test_table_counters_message_and_single_row(void) {
    Fx f;
    ASSERT(fx_open(&f, 4, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    ASSERT_EQ_INT(tui_table_first_visible(&t), 0, "first");
    ASSERT_EQ_INT(tui_table_last_visible(&t), -1, "no viewport yet");
    ASSERT_EQ_INT(t.total, 4, "total follows the count");
    tui_table_set_total(&t, 1000);
    ASSERT_EQ_INT(t.total, 1000, "a larger total");
    tui_table_set_total(&t, 2);
    ASSERT_EQ_INT(t.total, 4, "never below the count");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(tui_table_first_visible(&t), 0, "first after render");
    ASSERT_EQ_INT(tui_table_last_visible(&t), 2, "three rows under the header");
    tui_table_select(&t, 3);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(tui_table_first_visible(&t), 1, "scrolled");
    ASSERT_EQ_INT(tui_table_last_visible(&t), 3, "to the end");
    tui_table_set_count(&t, 3);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(tui_table_last_visible(&t), 2, "no row past the count");

    /* One row alone: the cursor moves and only the two rows change. */
    tui_table_select(&t, 0);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 0), ">", "cursor on row 0");
    tui_table_select(&t, 1);
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), 0), 1, "row 0 redrawn");
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), 1), 1, "row 1 redrawn");
    fx_show(&f);
    ASSERT_EQ_STR(pty_cell_text(f.s, 1, 0), " ", "cursor left row 0");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 0), ">", "cursor on row 1");
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), 7), 0, "not in the table");
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), -1), 0, "negative");
    tui_canvas two = tui_canvas_sub(tui_canvas_of(f.scr), tui_rect_make(0, 0, 2, 40));
    ASSERT_EQ_INT(tui_table_render_row(&t, two, 2), 0, "below the canvas");
    ASSERT_EQ_INT(tui_table_render_row(NULL, two, 0), 0, "NULL");

    /* A message instead of the header and the rows. */
    tui_table_set_message(&t, "No issues match.", TUI_STYLE_ERROR);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 0), "No issues match.", "the message");
    ASSERT_EQ_STR(rowtext(f.s, 1), "", "no rows");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 0, 0), 31, "in the style given");
    ASSERT_EQ_INT(tui_table_first_visible(&t), -1, "no range with a message");
    ASSERT_EQ_INT(tui_table_last_visible(&t), -1, "no range with a message");
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), 0), 0, "no row either");
    tui_table_set_message(&t, NULL, TUI_STYLE_DEFAULT);
    tui_table_set_count(&t, 0);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 0), "  KEY    TITLE                   N ST", "header over no rows");
    ASSERT_EQ_INT(tui_table_first_visible(&t), -1, "no rows: none");
    tui_table_render(NULL, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_close(&f);
}

/* ── Plain text ─────────────────────────────────────────────────────── */

static void test_table_plain_text(void) {
    tui_table t;
    make_table(&t, 256);
    char out[256];
    char w[64];
    int n = tui_table_format_row(&t, 40, 1, out, sizeof(out));
    snprintf(w, sizeof(w), "%-6s %-20s %4s %s", "A-2", "A title that is muc\xE2\x80\xA6", "1234", "DONE");
    ASSERT_EQ_STR(out, w, "a row as the table lays it out");
    ASSERT_EQ_INT(n, (int)strlen(w), "length");
    n = tui_table_format_row(&t, 0, 1, out, sizeof(out));
    ASSERT_EQ_STR(out, "A-2 A title that is much too long to fit 1234 DONE", "no cut, no padding");
    ASSERT(n > 0, "length");
    n = tui_table_format_row(&t, 29, 0, out, sizeof(out));
    snprintf(w, sizeof(w), "%-6s %-15s %4s", "A-1", "Short", "5");
    ASSERT_EQ_STR(out, w, "the hidden column is left out");
    n = tui_table_format_row(&t, 40, 2, out, sizeof(out));
    ASSERT_EQ_STR(out, "Group", "a section row is its text");
    n = tui_table_format_header(&t, 40, out, sizeof(out));
    snprintf(w, sizeof(w), "%-6s %-20s %4s %s", "KEY", "TITLE", "N", "ST");
    ASSERT_EQ_STR(out, w, "the header");
    n = tui_table_format_header(&t, 0, out, sizeof(out));
    ASSERT_EQ_STR(out, "KEY TITLE N ST", "the header, no padding");
    n = tui_table_format_row(&t, 40, 1, out, 10);
    ASSERT_EQ_INT(n, -1, "too small");
    ASSERT_EQ_STR(out, "A-2    A ", "cut and terminated");
    ASSERT_EQ_INT(tui_table_format_row(&t, 40, 9, out, sizeof(out)), -1, "no such row");
    ASSERT_EQ_INT(tui_table_format_row(&t, 40, -1, out, sizeof(out)), -1, "negative row");
    ASSERT_EQ_INT(tui_table_format_row(&t, 40, 0, out, 0), -1, "no room");
    ASSERT_EQ_INT(tui_table_format_row(NULL, 40, 0, out, sizeof(out)), -1, "NULL table");
    ASSERT_EQ_INT(tui_table_format_header(NULL, 40, out, sizeof(out)), -1, "NULL table");
    ASSERT_EQ_INT(tui_table_format_header(&t, 40, out, 0), -1, "no room");
    ASSERT_EQ_INT(tui_table_format_header(&t, 40, NULL, 4), -1, "NULL out");
    /* A section row that does not fit. */
    n = tui_table_format_row(&t, 40, 2, out, 3);
    ASSERT_EQ_INT(n, -1, "section: too small");
}

/* ── Spanned cells ──────────────────────────────────────────────────── */

typedef struct { int first, n; const char *text; int calls[4]; } SpanCtx;

static void span_row(void *ctx, int index, tui_table_row *r) {
    SpanCtx *sc = ctx;
    if (index >= 1) tui_table_row_span(r, sc->first, sc->n);
    if (index == 3) tui_table_row_span(r, 1, 1);   /* fewer than two: no span */
    if (index == 4) tui_table_row_span(r, -1, 3);  /* no such start: no span */
}

static void span_cell(void *ctx, int index, int col, tui_table_cell *c) {
    SpanCtx *sc = ctx;
    if (col >= 0 && col < 4 && index >= 1 && index <= 2) sc->calls[col]++;
    if (index >= 1 && index <= 2 && col == sc->first) tui_table_cell_put(c, sc->text, TUI_STYLE_DEFAULT);
    else tui_table_cell_put(c, "x", TUI_STYLE_DEFAULT);
}

static void test_table_span_two_columns(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    SpanCtx sc = { 1, 2, "one text over two columns", { 0 } };
    tui_table_model m = { span_row, span_cell, &sc };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_colors(&t, 256);
    tui_table_set_count(&t, 5);
    tui_table_select(&t, 2);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    /* TITLE (20) + blank + N (4) = 25 cells: the text is one piece, no gap. */
    char exp[128];
    want(exp, sizeof(exp), "  ", "x", "x", "x", "x");
    ASSERT_EQ_STR(rowtext(f.s, 1), exp, "an ordinary row is as before");
    snprintf(exp, sizeof(exp), "  %-6s %-25s %s", "x", "one text over two columns", "x");
    ASSERT_EQ_STR(rowtext(f.s, 2), exp, "span fits: no cut, one text, then ST");
    ASSERT_EQ_INT(sc.calls[2] , 0, "the cell callback is not called for a covered column");
    ASSERT(sc.calls[1] > 0, "it is called for the first column");
    /* The header is unchanged. */
    want(exp, sizeof(exp), "  ", "KEY", "TITLE", "N", "ST");
    ASSERT_EQ_STR(rowtext(f.s, 0), exp, "header unchanged");
    fx_close(&f);
}

static void test_table_span_long_and_selection(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 40) == 0, "fixtures");
    SpanCtx sc = { 1, 2, "a span text that is much longer than twenty five cells", { 0 } };
    tui_table_model m = { span_row, span_cell, &sc };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_colors(&t, 256);
    tui_table_set_count(&t, 3);
    tui_table_select(&t, 2);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    /* Cut at the end of the span, 24 cells and the "…". */
    ASSERT_EQ_STR(rowtext(f.s, 3), "> x      a span text that is much\xE2\x80\xA6 x",
                  "cut by the span, the ellipsis at its end");
    /* The cursor row: ">" and the selection background over the whole row. */
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 20), LEGEND_SEL_BG, "selection background across the span");
    ASSERT_EQ_STR(pty_cell_text(f.s, 3, 0), ">", "cursor mark");
    /* Text too long does not widen a column: TITLE keeps its 20 cells. */
    int w[4];
    tui_table_widths(&t, 40, w);
    ASSERT_EQ_INT(w[1], 20, "a spanned text widens no column");
    ASSERT_EQ_STR(pty_cell_text(f.s, 3, 35), "x", "the column after the span is where it was");
    fx_close(&f);
}

static void test_table_span_narrow_and_hidden(void) {
    Fx f;
    ASSERT(fx_open(&f, 6, 29) == 0, "fixtures");
    /* 29 cells: ST is hidden, TITLE is 15, N 4: the span is 20 wide. */
    SpanCtx sc = { 1, 2, "abcdefghijklmnopqrstuvwxyz", { 0 } };
    tui_table_model m = { span_row, span_cell, &sc };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_colors(&t, 256);
    tui_table_set_count(&t, 3);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 2), "  x      abcdefghijklmnopqrs\xE2\x80\xA6",
                  "narrow: cut to the shown columns of the span");
    /* The span reaching over a hidden column adds nothing for it. */
    sc.first = 2; sc.n = 2; sc.text = "n+st";
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    char exp[128];
    snprintf(exp, sizeof(exp), "  %-6s %-15s %s", "x", "x", "n+st");
    ASSERT_EQ_STR(rowtext(f.s, 2), exp, "span of N and the hidden ST");
    /* Every column of the span hidden: nothing drawn for it. */
    sc.first = 3; sc.n = 2;
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    snprintf(exp, sizeof(exp), "  %-6s %-15s %4s", "x", "x", "x");
    ASSERT_EQ_STR(rowtext(f.s, 2), exp, "a hidden span is not drawn");
    fx_close(&f);
}

static const tui_table_col g_hide_cols[] = {
    { "A", 4, 0, TUI_ALIGN_LEFT, 20, 0, 0 },   /* hidden below 20 */
    { "B", 4, 0, TUI_ALIGN_LEFT, 0,  0, 0 },
    { "C", 6, 0, TUI_ALIGN_RIGHT, 0, 0, 0 },
};

static void test_table_span_first_column_hidden(void) {
    SpanCtx sc = { 0, 3, "all three", { 0 } };
    tui_table_model m = { span_row, span_cell, &sc };
    tui_table t;
    tui_table_init(&t, g_hide_cols, 3, &m);
    tui_table_set_count(&t, 3);
    char out[128];
    /* 16 cells: A is hidden; the span starts at B, 4 + 1 + 6 = 11 wide, right aligned by A. */
    ASSERT(tui_table_format_row(&t, 16, 2, out, sizeof(out)) > 0, "format");
    ASSERT_EQ_STR(out, "all three", "text of the span of the shown columns, no padding at the end");
    ASSERT(tui_table_format_row(&t, 40, 2, out, sizeof(out)) > 0, "format wide");
    ASSERT_EQ_STR(out, "all three", "the span covers all three, last cell: no padding");
    tui_table_free(&t);
}

static void test_table_span_plain_text(void) {
    SpanCtx sc = { 1, 2, "one text over two columns", { 0 } };
    tui_table_model m = { span_row, span_cell, &sc };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_count(&t, 3);
    char out[256], w[64];
    ASSERT(tui_table_format_row(&t, 40, 1, out, sizeof(out)) > 0, "format");
    snprintf(w, sizeof(w), "%-6s %-25s %s", "x", "one text over two columns", "x");
    ASSERT_EQ_STR(out, w, "the span is one cell of 25");
    sc.text = "a span text that is much longer than twenty five cells";
    ASSERT(tui_table_format_row(&t, 40, 1, out, sizeof(out)) > 0, "format long");
    snprintf(w, sizeof(w), "%-6s %s\xE2\x80\xA6 %s", "x", "a span text that is much", "x");
    ASSERT_EQ_STR(out, w, "cut at the end of the span");
    ASSERT(tui_table_format_row(&t, 0, 1, out, sizeof(out)) > 0, "format, no cut");
    ASSERT_EQ_STR(out, "x a span text that is much longer than twenty five cells x", "no cut: the cells as they are");
    tui_table_row_span(NULL, 1, 2);
    tui_table_free(&t);
}

/* A FIT column is not widened by the spanned text. */
static void spanfit_row(void *ctx, int index, tui_table_row *r) { (void)ctx; (void)index; tui_table_row_span(r, 0, 2); }
static void spanfit_cell(void *ctx, int index, int col, tui_table_cell *c) {
    (void)ctx; (void)index;
    tui_table_cell_put(c, col == 0 ? "a long spanned text that would widen the column" : "y",
                       TUI_STYLE_DEFAULT);
}

static void test_table_span_does_not_widen(void) {
    static const tui_table_col cols[] = {
        { "A", 3, 30, TUI_ALIGN_LEFT, 0, 0, TUI_COL_FIT },
        { "B", 3, 30, TUI_ALIGN_LEFT, 0, 0, TUI_COL_FIT },
    };
    tui_table_model m = { spanfit_row, spanfit_cell, NULL };
    tui_table t;
    tui_table_init(&t, cols, 2, &m);
    tui_table_set_count(&t, 2);
    int w[2];
    tui_table_widths(&t, 80, w);
    ASSERT_EQ_INT(w[0], 3, "FIT A: only its minimum, the span asks nothing");
    ASSERT_EQ_INT(w[1], 3, "FIT B: the same");
    tui_table_free(&t);
}

/* ── Limits of the cell and the row ─────────────────────────────────── */

static void big_cell(void *ctx, int index, int col, tui_table_cell *c) {
    (void)ctx; (void)index; (void)col;
    static char big[2000];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    tui_table_cell_put(c, big, TUI_STYLE_DEFAULT);
    tui_table_cell_put(c, "\xE6\x97\xA5", TUI_STYLE_DEFAULT);  /* does not fit: dropped whole */
    tui_table_cell_put(c, NULL, TUI_STYLE_DEFAULT);
    tui_table_cell_put(c, "", TUI_STYLE_DEFAULT);
}

static void many_spans(void *ctx, int index, int col, tui_table_cell *c) {
    (void)ctx; (void)index; (void)col;
    for (int i = 0; i < 40; i++) tui_table_cell_put(c, "ab", TUI_STYLE_DEFAULT);
}

static void odd_row(void *ctx, int index, tui_table_row *r) {
    (void)ctx; (void)index;
    static char longtext[400];
    memset(longtext, 'y', sizeof(longtext) - 1);
    /* a wide character across the end of the row's text buffer */
    memcpy(longtext + 253, "\xE6\x97\xA5", 3);
    longtext[sizeof(longtext) - 1] = '\0';
    tui_table_row_kind(r, TUI_ROW_SECTION);
    tui_table_row_text(r, longtext);
    tui_table_row_text(r, NULL);
    tui_table_row_text(r, longtext);
    tui_table_row_mark(r, "", TUI_STYLE_DEFAULT);
    tui_table_row_mark(r, NULL, TUI_STYLE_DEFAULT);
    tui_table_row_mark(r, "\xE2\x98\x85 and more", TUI_STYLE_DEFAULT);
    tui_table_row_mark(r, "\xE2", TUI_STYLE_DEFAULT);
}

static void test_table_limits(void) {
    static const tui_table_col one[] = { { "C", 10, 0, TUI_ALIGN_LEFT, 0, 0, 0 } };
    tui_table_model m = { NULL, big_cell, NULL };
    tui_table t;
    tui_table_init(&t, one, 1, &m);
    tui_table_set_count(&t, 1);
    char out[2200];
    int n = tui_table_format_row(&t, 0, 0, out, sizeof(out));
    ASSERT_EQ_INT(n, 1023, "the cell holds a kilobyte; a wide character past it is dropped");
    m.cell = many_spans;
    tui_table_init(&t, one, 1, &m);
    tui_table_set_count(&t, 1);
    n = tui_table_format_row(&t, 0, 0, out, sizeof(out));
    ASSERT_EQ_INT(n, 48, "24 spans, the rest is dropped");

    m.row = odd_row;
    m.cell = NULL;
    tui_table_init(&t, one, 1, &m);
    tui_table_set_count(&t, 1);
    ASSERT_EQ_INT(tui_table_selected(&t), -1, "a section row is not selected");
    n = tui_table_format_row(&t, 0, 0, out, sizeof(out));
    ASSERT_EQ_INT(n, 253, "the row text is cut before the wide character that would not fit");
    Fx f;
    ASSERT(fx_open(&f, 2, 20) == 0, "fixtures");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_close(&f);
    /* No model at all, no columns at all. */
    tui_table e;
    tui_table_init(&e, NULL, 5, NULL);
    ASSERT_EQ_INT(e.ncols, 0, "no columns");
    tui_table_set_count(&e, 3);
    ASSERT_EQ_INT(tui_table_selected(&e), 0, "rows without a model are data rows");
    n = tui_table_format_row(&e, 20, 0, out, sizeof(out));
    ASSERT_EQ_INT(n, 0, "and empty");
    n = tui_table_format_header(&e, 20, out, sizeof(out));
    ASSERT_EQ_INT(n, 0, "header of nothing");
    ASSERT(fx_open(&f, 3, 20) == 0, "fixtures");
    tui_table_render(&e, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_close(&f);
    /* Cell and row functions do nothing for NULL. */
    tui_table_row_kind(NULL, TUI_ROW_DATA);
    tui_table_row_style(NULL, TUI_STYLE_DEFAULT);
    tui_table_row_mark(NULL, "x", TUI_STYLE_DEFAULT);
    tui_table_row_text(NULL, "x");
    tui_table_cell_prefix(NULL, "x", TUI_STYLE_DEFAULT);
    tui_table_cell_put(NULL, "x", TUI_STYLE_DEFAULT);
}

/* The background of the selected row (the first under the header) as drawn. */
static int selection_bg(Fx *f, tui_table *t) {
    tui_table_render(t, tui_canvas_of(f->scr), TUI_STYLE_DEFAULT);
    fx_show(f);
    return pty_cell_bg(f->s, 1, 10);
}

/* The table takes the depth a new screen takes (tui_table_init(3): from
 * $TERM and $COLORTERM, read by the library alone) and keeps it, whatever
 * its screen is set to later. */
static void test_table_colour_depth_of_a_new_screen(void) {
    static const int depth[] = { 16, 8, 256 }, bg[] = { PTY_BG_BLUE, PTY_BG_DEFAULT, PTY_COLOR_IDX(17) };
    tui_table t;
    make_table(&t, 0);
    Fx f;
    ASSERT(fx_open(&f, 8, 40) == 0, "fixtures");
    ASSERT_EQ_INT(t.colors, tui_screen_colors(f.scr), "the depth of a new screen");
    int own = t.colors == 256 ? bg[2] : t.colors == 16 ? bg[0] : bg[1];
    for (int i = 0; i < 3; i++, tui_screen_set_colors(f.scr, depth[i % 3]))
        ASSERT_EQ_INT(selection_bg(&f, &t), own, "the table keeps its depth");
    tui_table_set_colors(&t, 16);
    tui_screen_set_colors(f.scr, 8);
    ASSERT_EQ_INT(selection_bg(&f, &t), PTY_BG_BLUE, "the depth set on the table");
    fx_close(&f);
}

/* ── Marked rows ────────────────────────────────────────────────────── */

typedef struct { int ids[8]; } IdMap;

static uint64_t id_of(void *ctx, int index) {
    return (uint64_t)((IdMap *)ctx)->ids[index];
}

static void space(tui_event *ev) {
    memset(ev, 0, sizeof(*ev));
    ev->type = TUI_EV_KEY;
    ev->key = TUI_KEY_CHAR;
    ev->cp = ' ';
    ev->utf8[0] = ' ';
}

static void test_table_marks_space_and_iteration(void) {
    static const Item items[] = {
        { "",  "head", "", 0, 1, NULL, { 0, 0, 0 } },   /* 0 section */
        { "a", "a", "", 1, 0, NULL, { 0, 0, 0 } },
        { "b", "b", "", 2, 0, NULL, { 0, 0, 0 } },
        { "",  "mid", "", 0, 1, NULL, { 0, 0, 0 } },   /* 3 section */
        { "c", "c", "", 3, 0, NULL, { 0, 0, 0 } },
    };
    tui_table_model m = { model_row, model_cell, (void *)items };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_count(&t, 5);
    tui_event ev;
    space(&ev);
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 0, "Space is not ours without the flag");
    ASSERT_EQ_INT(tui_table_marked_count(&t), 0, "nothing marked");
    t.flags |= TUI_TABLE_MARKS;
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 1, "Space handled");
    ASSERT_EQ_INT(tui_table_marked(&t, 1), 1, "row 1 marked");
    ASSERT_EQ_INT(tui_table_selected(&t), 2, "and the cursor moved down");
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 4, "down passes the section");
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 4, "at the last row it stays");
    ASSERT_EQ_INT(tui_table_marked(&t, 4), 1, "marked");
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_marked(&t, 4), 0, "Space again unmarks");
    ASSERT_EQ_INT(tui_table_marked_count(&t), 2, "count");
    int seen[4], n = 0;
    for (int i = tui_table_next_marked(&t, -1); i >= 0; i = tui_table_next_marked(&t, i))
        seen[n++] = i;
    ASSERT_EQ_INT(n, 2, "two marked rows iterated");
    ASSERT_EQ_INT(seen[0], 1, "first");
    ASSERT_EQ_INT(seen[1], 2, "second");
    ASSERT_EQ_INT(tui_table_next_marked(&t, 2), -1, "none after the last");
    ASSERT_EQ_INT(tui_table_marked(&t, 0), 0, "a section row is not marked");
    ASSERT_EQ_INT(tui_table_set_marked(&t, 0, 1), 0, "marking a section row is a no-op");
    ASSERT_EQ_INT(tui_table_marked_count(&t), 2, "still two");
    ASSERT_EQ_INT(tui_table_marked(&t, -1), 0, "out of range");
    ASSERT_EQ_INT(tui_table_marked(&t, 99), 0, "out of range");
    ASSERT_EQ_INT(tui_table_marked(NULL, 1), 0, "NULL table");
    errno = 0;
    ASSERT_EQ_INT(tui_table_set_marked(&t, 99, 1), -1, "no such row");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_table_toggle_mark(&t, -1), -1, "toggle: no such row");
    ASSERT_EQ_INT(tui_table_set_marked(NULL, 1, 1), -1, "NULL table");

    tui_table_invert_marks(&t);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 1, "inverted: only row 4");
    ASSERT_EQ_INT(tui_table_marked(&t, 4), 1, "row 4");
    tui_table_mark_all(&t);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 3, "all data rows, no section row");
    ASSERT_EQ_INT(tui_table_set_marked(&t, 2, 0), 0, "unmark");
    ASSERT_EQ_INT(tui_table_set_marked(&t, 2, 0), 0, "unmark again: no change");
    ASSERT_EQ_INT(tui_table_marked_count(&t), 2, "two");
    tui_table_clear_marks(&t);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 0, "cleared");
    ASSERT_EQ_INT(tui_table_next_marked(&t, -1), -1, "none");
    tui_table_clear_marks(NULL);
    ASSERT_EQ_INT(tui_table_next_marked(NULL, -1), -1, "NULL");
    ASSERT_EQ_INT(tui_table_marked_count(NULL), 0, "NULL");
    ASSERT_EQ_INT(tui_table_mark_all(NULL), -1, "NULL");

    /* Keyed by index: a smaller list drops the marks past its end. */
    tui_table_set_marked(&t, 1, 1);
    tui_table_set_marked(&t, 4, 1);
    tui_table_set_count(&t, 3);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 1, "the mark of row 4 went with the row");
    tui_table_set_count(&t, 5);
    ASSERT_EQ_INT(tui_table_marked(&t, 4), 0, "and does not come back");
    tui_table_free(&t);
    tui_table_free(&t);
    tui_table_free(NULL);
}

static void test_table_marks_follow_the_row_id(void) {
    static const Item items[] = {
        { "a", "a", "", 1, 0, NULL, { 0, 0, 0 } },
        { "b", "b", "", 2, 0, NULL, { 0, 0, 0 } },
        { "c", "c", "", 3, 0, NULL, { 0, 0, 0 } },
    };
    IdMap map = { { 10, 20, 30 } };
    tui_table_model m = { model_row, model_cell, (void *)items };
    tui_table t;
    tui_table_init(&t, g_cols, 4, &m);
    tui_table_set_row_id(&t, id_of, &map);
    tui_table_set_count(&t, 3);
    tui_table_set_marked(&t, 0, 1);  /* id 10 */
    tui_table_set_marked(&t, 2, 1);  /* id 30 */
    /* A reload in another order: 30 first, then 20, then 10. */
    map.ids[0] = 30; map.ids[1] = 20; map.ids[2] = 10;
    ASSERT_EQ_INT(tui_table_marked(&t, 0), 1, "id 30 is row 0 now");
    ASSERT_EQ_INT(tui_table_marked(&t, 1), 0, "id 20 is not marked");
    ASSERT_EQ_INT(tui_table_marked(&t, 2), 1, "id 10 is row 2 now");
    /* A filter that leaves one row: the other marks stay in the set. */
    map.ids[0] = 20;
    tui_table_set_count(&t, 1);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 2, "hidden marks are counted");
    ASSERT_EQ_INT(tui_table_next_marked(&t, -1), -1, "none of the listed rows");
    tui_table_invert_marks(&t);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 3, "the listed row joins, hidden stay");
    ASSERT_EQ_INT(tui_table_marked(&t, 0), 1, "row 0");
    /* The same callback again keeps the marks, another one drops them. */
    tui_table_set_row_id(&t, id_of, &map);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 3, "unchanged callback keeps them");
    IdMap other = map;
    tui_table_set_row_id(&t, id_of, &other);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 0, "another callback starts empty");
    /* Equal ids of two rows are one mark. */
    map.ids[0] = 5;
    other.ids[0] = 5; other.ids[1] = 5;
    tui_table_set_count(&t, 2);
    tui_table_mark_all(&t);
    ASSERT_EQ_INT(tui_table_marked_count(&t), 1, "duplicate ids collapse");
    tui_table_set_row_id(NULL, id_of, NULL);
    tui_table_free(&t);
}

static void test_table_marks_drawn(void) {
    Fx f;
    ASSERT(fx_open(&f, 5, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    t.flags |= TUI_TABLE_MARKS;
    tui_table_set_marked(&t, 0, 1);
    tui_table_set_marked(&t, 3, 1);   /* has its own mark glyph "*" in red */
    tui_table_select(&t, 1);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    char w[128];
    want(w, sizeof(w), " *", "A-1", "Short", "5", "NEW");
    ASSERT_EQ_STR(rowtext(f.s, 1), w, "a marked row: the star beside the gutter");
    ASSERT_EQ_INT(strncmp(rowtext(f.s, 2), "> A-2", 5), 0, "the cursor row, unmarked");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 1, 1) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "the star is bold");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 1), 0, "an unselected marked row has no background");
    ASSERT_EQ_INT(rowtext(f.s, 4)[0] == ' ' && rowtext(f.s, 4)[1] == '*', 1, "row 3 star");
    ASSERT_EQ_STR(pty_cell_text(f.s, 4, 1), "*", "row 3 has the star");
    ASSERT(pty_cell_fg(f.s, 4, 1) != PTY_COLOR_IDX(1), "it replaces the red glyph");
    /* Marked and selected: the star sits on the selection background. */
    tui_table_select(&t, 0);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(rowtext(f.s, 1)[0] == '>' && rowtext(f.s, 1)[1] == '*', 1, ">* together");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 1) == LEGEND_SEL_BG, 1, "star on the selection");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 0) == LEGEND_SEL_BG, 1, "and the '>'");
    tui_table_free(&t);
    fx_close(&f);
}

/* ── Footer rows ────────────────────────────────────────────────────── */

static void foot_cell(void *ctx, int row, int col, tui_table_cell *c) {
    (void)ctx;
    if (row == 0) {
        if (col == 0) tui_table_cell_put(c, "TOTAL", TUI_STYLE_DEFAULT);
        else if (col == 2) tui_table_cell_put(c, "1246", tui_style_make(TUI_GREEN, TUI_COLOR_DEFAULT, 0));
    } else if (col == 1) {
        tui_table_cell_put(c, "second footer row", TUI_STYLE_DEFAULT);
    }
}

static void test_table_footer(void) {
    Fx f;
    ASSERT(fx_open(&f, 7, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    ASSERT_EQ_INT(tui_table_set_footer(&t, 2, foot_cell, NULL), 0, "footer set");
    tui_table_select(&t, 3);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 4, "the viewport is the canvas less header and footer");
    fx_show(&f);
    char foot0[64], foot1[64];
    want(foot0, sizeof(foot0), "", "TOTAL", "", "1246", "");
    want(foot1, sizeof(foot1), "", "", "second footer row", "", "");
    ASSERT_EQ_STR(rowtext(f.s, 5), foot0, "footer row 0 on the second last line");
    ASSERT_EQ_STR(rowtext(f.s, 6), foot1, "footer row 1 on the last line");
    ASSERT_EQ_STR(pty_cell_text(f.s, 5, 30), "1", "the total starts at the left edge of column N");
    ASSERT_EQ_STR(pty_cell_text(f.s, 5, 33), "6", "and ends at its right edge: right-aligned");
    ASSERT_EQ_STR(pty_cell_text(f.s, 5, 34), " ", "and nothing after it");
    ASSERT(strstr(rowtext(f.s, 1), "A-1") != NULL, "the body is above");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 5, 2) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "footer in the header style");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 5, 31), 32, "a cell keeps its own colour");
    for (int col = 0; col < 40; col++)
        ASSERT_EQ_INT(pty_cell_bg(f.s, 5, col), 0, "footer: no selection background");
    ASSERT_EQ_INT(tui_table_selected(&t), 3, "the selection is a body row");
    tui_event ev;
    key(&ev, TUI_KEY_END);
    tui_table_handle(&t, &ev);
    ASSERT_EQ_INT(tui_table_selected(&t), 3, "End stops at the last body row");
    ASSERT_EQ_INT(tui_table_last_visible(&t), 3, "the footer is no visible row");

    /* The footer alone, and in plain text. */
    tui_screen_clear(f.scr, TUI_STYLE_DEFAULT);
    tui_table_render_footer(&t, tui_canvas_of(f.scr));
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 5), foot0, "render_footer draws row 0");
    ASSERT_EQ_STR(rowtext(f.s, 1), "", "and not the body");
    char out[128];
    char plain0[80];
    snprintf(plain0, sizeof(plain0), "%s ", foot0 + 2);  /* no gutter; a blank before the empty last cell */
    ASSERT_EQ_INT(tui_table_format_footer(&t, 40, 0, out, sizeof(out)), (int)strlen(plain0),
                  "format_footer length");
    ASSERT_EQ_STR(out, plain0, "format_footer is the footer line");
    ASSERT_EQ_INT(tui_table_format_footer(&t, 0, 0, out, sizeof(out)), 12, "unpadded");
    ASSERT_EQ_STR(out, "TOTAL  1246 ", "no cut, no padding, empty cells between");
    ASSERT_EQ_INT(tui_table_format_footer(&t, 40, 2, out, sizeof(out)), -1, "no such row");
    ASSERT_EQ_INT(tui_table_format_footer(&t, 40, -1, out, sizeof(out)), -1, "negative row");
    ASSERT_EQ_INT(tui_table_format_footer(&t, 40, 0, out, 4), -1, "too small");
    ASSERT_EQ_INT(tui_table_format_footer(NULL, 40, 0, out, sizeof(out)), -1, "NULL table");

    /* A message hides it; removing it gives the lines back. */
    tui_table_set_message(&t, "empty", TUI_STYLE_DEFAULT);
    tui_screen_clear(f.scr, TUI_STYLE_DEFAULT);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 5), "", "no footer in front of a message");
    tui_table_set_message(&t, NULL, TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(tui_table_set_footer(&t, 0, NULL, NULL), 0, "footer removed");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 6, "the whole area is the body again");
    ASSERT_EQ_INT(tui_table_format_footer(&t, 40, 0, out, sizeof(out)), -1, "no footer");
    tui_table_free(&t);
    fx_close(&f);
}

static void test_table_footer_with_scroll_bar(void) {
    Fx f;
    ASSERT(fx_open(&f, 4, 40) == 0, "fixtures");
    tui_table t;
    make_table(&t, 256);
    tui_table_set_footer(&t, 1, foot_cell, NULL);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 2, "two body rows of four");
    fx_show(&f);
    /* The columns are one cell narrower (the bar), the footer with them. */
    ASSERT(strstr(rowtext(f.s, 3), "TOTAL") != NULL, "the footer is drawn");
    ASSERT_EQ_STR(pty_cell_text(f.s, 3, 39), " ", "the bar does not reach the footer");
    ASSERT(pty_cell_text(f.s, 1, 39)[0] != '\0', "the bar is beside the body");
    tui_screen_clear(f.scr, TUI_STYLE_DEFAULT);
    tui_table_render_footer(&t, tui_canvas_of(f.scr));
    fx_show(&f);
    ASSERT(strstr(rowtext(f.s, 3), "TOTAL") != NULL, "render_footer keeps to the narrower width");
    tui_table_free(&t);
    fx_close(&f);

    /* A canvas with no room for it: the header wins, nothing is drawn over it. */
    ASSERT(fx_open(&f, 1, 40) == 0, "fixtures");
    make_table(&t, 256);
    tui_table_set_footer(&t, 1, foot_cell, NULL);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(t.lv.rows_visible, 0, "no body");
    fx_show(&f);
    ASSERT(strstr(rowtext(f.s, 0), "KEY") != NULL, "the header stays");
    tui_table_free(&t);
    fx_close(&f);
}

static void test_table_footer_arguments(void) {
    tui_table t;
    make_table(&t, 256);
    errno = 0;
    ASSERT_EQ_INT(tui_table_set_footer(NULL, 1, foot_cell, NULL), -1, "NULL table");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    errno = 0;
    ASSERT_EQ_INT(tui_table_set_footer(&t, -1, foot_cell, NULL), -1, "negative rows");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    errno = 0;
    ASSERT_EQ_INT(tui_table_set_footer(&t, 1, NULL, NULL), -1, "rows without a callback");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_table_set_footer(&t, 1, foot_cell, NULL), 0, "set");
    ASSERT_EQ_INT(tui_table_set_footer(&t, 2, foot_cell, NULL), 0, "set again: the same footer");
    char out[64];
    ASSERT(tui_table_format_footer(&t, 0, 1, out, sizeof(out)) > 0, "two rows now");
    tui_screen *scr = tui_screen_new(3, 40);
    tui_table_render_footer(NULL, tui_canvas_of(scr));
    tui_screen_free(scr);
    tui_table_free(&t);
    ASSERT_EQ_INT(tui_table_format_footer(&t, 0, 0, out, sizeof(out)), -1, "freed: none");
}

/* ── Data types: identifiers, dates and numbers are never cut ────────── */

static const char *const g_typed[][4] = {
    { "TUI-155",  "Mon 12:30",       "7",     "a note" },
    { "DEV-1",    "Wednesday 23:59", "12345", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\xA1\xE3\x83\xA2" },
    { "V-2.10.3", "Fri 01:00",       "0",     "short" },
};

static void typed_cell(void *ctx, int i, int col, tui_table_cell *c) {
    (void)ctx;
    tui_table_cell_put(c, g_typed[i][col], TUI_STYLE_DEFAULT);
}

static void typed_foot(void *ctx, int row, int col, tui_table_cell *c) {
    (void)ctx;
    (void)row;
    if (col == 2) tui_table_cell_put(c, "12352", TUI_STYLE_DEFAULT);
}

/* The key's width 3 and the date's weight are what a program may still
 * give: an identifier and a date take their whole content anyway. */
static const tui_table_col g_typed_cols[] = {
    { "KEY",  3, 0, TUI_ALIGN_LEFT,  0, 0, TUI_COL_IDENT },
    { "WHEN", 0, 4, TUI_ALIGN_LEFT,  0, 0, TUI_COL_DATE },
    { "N",    2, 0, TUI_ALIGN_RIGHT, 0, 0, TUI_COL_NUMBER },
    { "NOTE", 6, 1, TUI_ALIGN_LEFT,  0, 0, TUI_COL_TEXT },
};

static void make_typed(tui_table *t, const tui_table_col *cols) {
    tui_table_model m = { NULL, typed_cell, NULL };
    tui_table_init(t, cols, 4, &m);
    tui_table_set_colors(t, 256);
    tui_table_set_count(t, 3);
}

static void test_table_types_widths(void) {
    tui_table t;
    make_typed(&t, g_typed_cols);
    int w[4];
    /* Wide: each typed column as its longest cell (the key 8, the date
     * with the longest day name 15, the number 5), the text the rest. */
    ASSERT_EQ_INT(tui_table_widths(&t, 80, w), 4, "80: four columns");
    ASSERT_EQ_INT(w[0], 8, "80: the key whole, not its width 3");
    ASSERT_EQ_INT(w[1], 15, "80: the date whole, its weight ignored");
    ASSERT_EQ_INT(w[2], 5, "80: the number whole");
    ASSERT_EQ_INT(w[3], 80 - 2 - 3 - 28, "80: the text takes the free width");
    /* Narrow: the typed columns stay, the text gives way, below its own
     * minimum, down to one cell. */
    tui_table_widths(&t, 41, w);
    ASSERT_EQ_INT(w[3], 8, "41: the text at 8");
    tui_table_widths(&t, 36, w);
    ASSERT_EQ_INT(w[0] + w[1] + w[2], 28, "36: the typed columns unchanged");
    ASSERT_EQ_INT(w[3], 3, "36: the text below its minimum");
    tui_table_widths(&t, 20, w);
    ASSERT_EQ_INT(w[0], 8, "20: the key still whole");
    ASSERT_EQ_INT(w[1], 15, "20: the date still whole");
    ASSERT_EQ_INT(w[2], 5, "20: the number still whole");
    ASSERT_EQ_INT(w[3], 1, "20: the text at one cell");

    /* A text column without a weight takes the free width beside typed ones. */
    static const tui_table_col fixed[] = {
        { "KEY",  0, 0, TUI_ALIGN_LEFT,  0, 0, TUI_COL_IDENT },
        { "WHEN", 9, 0, TUI_ALIGN_LEFT,  0, 0, TUI_COL_DATE | TUI_COL_FIT },
        { "N",    0, 0, TUI_ALIGN_RIGHT, 0, 0, TUI_COL_NUMBER },
        { "NOTE", 6, 0, TUI_ALIGN_LEFT,  0, 0, TUI_COL_TEXT },
    };
    tui_table t2;
    make_typed(&t2, fixed);
    tui_table_widths(&t2, 60, w);
    ASSERT_EQ_INT(w[1], 15, "a FIT date: whole all the same");
    ASSERT_EQ_INT(w[3], 60 - 2 - 3 - 28, "the unweighted text column takes the rest");
    tui_table_free(&t2);
    /* Only typed columns: nothing takes the rest, nothing breaks. */
    tui_table t3;
    make_typed(&t3, fixed);
    t3.ncols = 3;
    tui_table_widths(&t3, 60, w);
    ASSERT_EQ_INT(w[0] + w[1] + w[2], 28, "typed only: their content");
    tui_table_free(&t3);
    tui_table_free(&t);
}

static void test_table_types_render_wide_and_narrow(void) {
    Fx f;
    tui_table t;
    make_typed(&t, g_typed_cols);
    tui_table_select(&t, 1);
    /* Wide: everything whole, the CJK text measured by display width. */
    ASSERT_EQ_INT(fx_open(&f, 5, 60), 0, "fixture 60");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    const char *const wide[] = {
        "  KEY      WHEN                N NOTE",
        "  TUI-155  Mon 12:30           7 a note",
        "> DEV-1    Wednesday 23:59 12345 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\xA1\xE3\x83\xA2",
        "  V-2.10.3 Fri 01:00           0 short",
        "", NULL };
    ASSERT_SCREEN_EQ(f.s, wide);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 50), LEGEND_SEL_BG, "the selection fills the row");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 0, 2) & PTY_ATTR_BOLD, PTY_ATTR_BOLD, "header bold");
    fx_close(&f);

    /* Narrow (36): the identifier, the date and the number whole; only the
     * text is cut, with the ellipsis, a wide character never halved. */
    ASSERT_EQ_INT(fx_open(&f, 5, 36), 0, "fixture 36");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    const char *const narrow[] = {
        "  KEY      WHEN                N NO\xE2\x80\xA6",
        "  TUI-155  Mon 12:30           7 a \xE2\x80\xA6",
        "> DEV-1    Wednesday 23:59 12345 \xE6\x97\xA5\xE2\x80\xA6",
        "  V-2.10.3 Fri 01:00           0 sh\xE2\x80\xA6",
        "", NULL };
    ASSERT_SCREEN_EQ(f.s, narrow);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 2), 97, "selected text bright white");
    fx_close(&f);

    /* Plain text: the typed cells whole, the text cut as on the screen. */
    char out[128];
    ASSERT(tui_table_format_row(&t, 36, 1, out, sizeof(out)) > 0, "format");
    ASSERT_EQ_STR(out, "DEV-1    Wednesday 23:59 12345 \xE6\x97\xA5\xE2\x80\xA6", "plain row");
    ASSERT(tui_table_format_row(&t, 20, 1, out, sizeof(out)) > 0, "format narrow");
    ASSERT_EQ_STR(out, "DEV-1    Wednesday 23:59 12345 \xE2\x80\xA6",
                  "plain text is not a screen: the typed cells whole, never cut");
    tui_table_free(&t);
}

static void test_table_types_scroll_sideways(void) {
    Fx f;
    tui_table t;
    make_typed(&t, g_typed_cols);
    tui_event ev;
    /* Not scrolled: h, l and the arrows are the program's. */
    ASSERT_EQ_INT(fx_open(&f, 6, 30), 0, "fixture 30");
    key(&ev, TUI_KEY_LEFT);
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 0, "before a render: Left not handled");

    /* 30 cells: KEY 8, WHEN 15, N 5, NOTE 1 and the blanks need 34; the
     * table shows whole columns from the first one and says so. */
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(t.lv.rows_visible, 4, "the hint line is not a row");
    const char *const left[] = {
        "  KEY      WHEN",
        "> TUI-155  Mon 12:30",
        "  DEV-1    Wednesday 23:59",
        "  V-2.10.3 Fri 01:00",
        "",
        "h/l columns 1-2 of 4 \xE2\x96\xB6",
        NULL };
    ASSERT_SCREEN_EQ(f.s, left);
    ASSERT_EQ_INT(pty_cell_attr(f.s, 5, 0) & PTY_ATTR_DIM, PTY_ATTR_DIM, "the hint is dim");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 1, 25), LEGEND_SEL_BG, "the selection fills the row");

    /* l: one column further; the end is reached at the second column. */
    tui_event l;
    memset(&l, 0, sizeof(l));
    l.type = TUI_EV_KEY;
    l.key = TUI_KEY_CHAR;
    l.cp = 'l';
    ASSERT_EQ_INT(tui_table_handle(&t, &l), 1, "l handled");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    const char *const right[] = {
        "  WHEN                N \xE2\x80\xA6",
        "> Mon 12:30           7 \xE2\x80\xA6",
        "  Wednesday 23:59 12345 \xE2\x80\xA6",
        "  Fri 01:00           0 \xE2\x80\xA6",
        "",
        "h/l \xE2\x97\x80 columns 2-4 of 4",
        NULL };
    ASSERT_SCREEN_EQ(f.s, right);
    key(&ev, TUI_KEY_RIGHT);
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 1, "Right at the end: handled");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_SCREEN_EQ(f.s, right);
    /* The single-row and part renders draw the same window. */
    tui_table_select(&t, 2);
    ASSERT_EQ_INT(tui_table_render_row(&t, tui_canvas_of(f.scr), 2), 1, "row drawn");
    tui_table_render_header(&t, tui_canvas_of(f.scr));
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 3), "> Fri 01:00           0 \xE2\x80\xA6", "the row in the window");
    ASSERT_EQ_STR(rowtext(f.s, 0), "  WHEN                N \xE2\x80\xA6", "the header in the window");

    /* h and Left go back; at the first column they are still the table's. */
    l.cp = 'h';
    ASSERT_EQ_INT(tui_table_handle(&t, &l), 1, "h handled");
    key(&ev, TUI_KEY_LEFT);
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 1, "Left at the start: handled");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 0), "  KEY      WHEN", "back at the first column");
    /* Another key, or one with a modifier, is not a sideways move. */
    l.cp = 'x';
    ASSERT_EQ_INT(tui_table_handle(&t, &l), 0, "x not handled");
    key(&ev, TUI_KEY_LEFT);
    ev.mods = TUI_MOD_CTRL;
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 0, "Ctrl-Left not handled");
    memset(&ev, 0, sizeof(ev));
    ev.type = TUI_EV_RESIZE;
    ASSERT_EQ_INT(tui_table_handle(&t, &ev), 0, "not a key");

    /* The footer stays above the hint line, in the same window. */
    ASSERT_EQ_INT(tui_table_set_footer(&t, 1, typed_foot, NULL), 0, "footer");
    l.cp = 'l';
    tui_table_handle(&t, &l);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 4), "                  12352", "the footer row in the window");
    ASSERT_EQ_STR(rowtext(f.s, 5), "h/l \xE2\x97\x80 columns 2-4 of 4", "the hint under it");
    tui_screen_fill(f.scr, 4, 0, 30, ' ', TUI_STYLE_DEFAULT);
    tui_table_render_footer(&t, tui_canvas_of(f.scr));
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 4), "                  12352", "the footer alone");
    tui_table_set_footer(&t, 0, NULL, NULL);
    fx_close(&f);

    /* Wide again: no sideways move, the keys are the program's again. */
    ASSERT_EQ_INT(fx_open(&f, 6, 60), 0, "fixture 60");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 0), "  KEY      WHEN                N NOTE", "all the columns");
    ASSERT_EQ_STR(rowtext(f.s, 5), "", "no hint line");
    l.cp = 'h';
    ASSERT_EQ_INT(tui_table_handle(&t, &l), 0, "wide: h not handled");
    fx_close(&f);

    /* A message in front of the rows: nothing scrolls. */
    ASSERT_EQ_INT(fx_open(&f, 6, 30), 0, "fixture 30 again");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    tui_table_set_message(&t, "could not be read", TUI_STYLE_DEFAULT);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    ASSERT_EQ_INT(tui_table_handle(&t, &l), 0, "a message: h not handled");
    fx_close(&f);
    tui_table_free(&t);
}

/* Many rows beside a narrow line: the scroll bar and the hint line together;
 * a line too short for one whole typed column shows it from its start. */
static void test_table_types_scroll_bar_and_tiny(void) {
    static const tui_table_col cols[] = {
        { "KEY",  0, 0, TUI_ALIGN_LEFT, 0, 0, TUI_COL_IDENT },
        { "WHEN", 0, 0, TUI_ALIGN_LEFT, 0, 0, TUI_COL_DATE },
    };
    tui_table_model m = { NULL, typed_cell, NULL };
    tui_table t;
    tui_table_init(&t, cols, 2, &m);
    tui_table_set_count(&t, 3);
    Fx f;
    ASSERT_EQ_INT(fx_open(&f, 4, 20), 0, "fixture");
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_INT(t.lv.rows_visible, 2, "header, two rows, the hint");
    ASSERT_EQ_STR(rowtext(f.s, 1), "> TUI-155          \xE2\x96\x88",
                  "the key whole, the date not cut into, the bar at the edge");
    ASSERT_EQ_STR(rowtext(f.s, 3), "h/l columns 1-1 of 2", "the hint: the keys first, the end clipped");
    fx_close(&f);
    /* Narrower than the gutter and the date: the date from its start. */
    ASSERT_EQ_INT(fx_open(&f, 4, 8), 0, "fixture 8");
    tui_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = TUI_EV_KEY;
    ev.key = TUI_KEY_CHAR;
    ev.cp = 'l';
    tui_table_handle(&t, &ev);
    tui_table_render(&t, tui_canvas_of(f.scr), TUI_STYLE_DEFAULT);
    fx_show(&f);
    ASSERT_EQ_STR(rowtext(f.s, 0), "  WHEN", "the last column alone");
    fx_close(&f);
    tui_table_free(&t);
}

static const TestCase tests[] = {
    TEST_CASE(test_table_widths),
    TEST_CASE(test_table_fit),
    TEST_CASE(test_table_render_256),
    TEST_CASE(test_table_render_colour_depths),
    TEST_CASE(test_table_selection_colour_mapping),
    TEST_CASE(test_table_cuts_and_alignment),
    TEST_CASE(test_table_header_and_ruler),
    TEST_CASE(test_table_row_style_and_sections),
    TEST_CASE(test_table_span_two_columns),
    TEST_CASE(test_table_span_long_and_selection),
    TEST_CASE(test_table_span_narrow_and_hidden),
    TEST_CASE(test_table_span_first_column_hidden),
    TEST_CASE(test_table_span_plain_text),
    TEST_CASE(test_table_span_does_not_widen),
    TEST_CASE(test_table_navigation_skips_sections),
    TEST_CASE(test_table_heading_stays_above_first_row),
    TEST_CASE(test_table_counters_message_and_single_row),
    TEST_CASE(test_table_plain_text),
    TEST_CASE(test_table_limits),
    TEST_CASE(test_table_colour_depth_of_a_new_screen),
    TEST_CASE(test_table_marks_space_and_iteration),
    TEST_CASE(test_table_marks_follow_the_row_id),
    TEST_CASE(test_table_marks_drawn),
    TEST_CASE(test_table_footer),
    TEST_CASE(test_table_footer_with_scroll_bar),
    TEST_CASE(test_table_footer_arguments),
    TEST_CASE(test_table_types_widths),
    TEST_CASE(test_table_types_render_wide_and_narrow),
    TEST_CASE(test_table_types_scroll_sideways),
    TEST_CASE(test_table_types_scroll_bar_and_tiny),
};

int main(int argc, char **argv) {
    return RUN_SUITE("table", tests, 160);
}
