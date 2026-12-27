/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the pages of the lists and tables (listview, table, tree, histview). */

#include "gallery.h"

#include <stdio.h>
#include <string.h>

/* ── listview ────────────────────────────────────────────────────────── */

typedef struct { tui_listview lv; int mode; } lv_state;

static const char *const g_lv_text[] = {
    "A short row", "Árvíztűrő tükörfúrógép", "\xE4\xB8\xAD\xE6\x96\x87 wide characters, two columns each",
    "A row far longer than the width of the pane, so that it is clipped at the edge of the list and does not wrap",
    "", "tab\tand text", "The last of the odd rows" };
#define N_LV_TEXT ((int)(sizeof g_lv_text / sizeof g_lv_text[0]))

static const char *const g_lv_items[] = { "5 rows", "200 rows", "empty", "wide, long, empty rows" };
static const gal_option g_lv_opts[] = {
    { "items", "tui_listview_set_count", g_lv_items, 4 } };

static void lv_setup(void *st, const int *v) {
    lv_state *s = st;
    static const int counts[] = { 5, 200, 0, N_LV_TEXT };
    s->mode = v[0];
    tui_listview_init(&s->lv);
    tui_listview_set_count(&s->lv, counts[v[0]]);
}

static void lv_draw_row(void *ctx, tui_canvas row, int index, int selected) {
    const lv_state *s = ctx;
    char text[64];
    tui_style st = selected ? TUI_STYLE_SELECTION : gal_plain();
    if (selected) tui_canvas_clear(row, st);
    if (s->mode == 3) tui_canvas_put(row, 0, 0, g_lv_text[index], st);
    else {
        snprintf(text, sizeof text, "Row number %d", index + 1);
        tui_canvas_put(row, 0, 0, text, st);
    }
}

static int lv_key(void *st, const tui_event *ev) {
    lv_state *s = st;
    if (gal_is_char(ev, 'm')) tui_listview_select(&s->lv, s->lv.count / 2);
    else if (gal_is_char(ev, 'z')) tui_listview_reveal_selected(&s->lv);
    else return tui_listview_handle(&s->lv, ev) ? GK_USED : GK_PASS;
    return GK_USED;
}

static void lv_draw(void *st, tui_canvas c) {
    lv_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_canvas list = tui_canvas_sub(c, tui_rect_make(0, 0, rows - 3, tui_canvas_cols(c)));
    if (s->lv.count == 0) gal_line(list, 0, "(an empty list: nothing to select)", TUI_STYLE_HINT);
    else tui_listview_render(&s->lv, list, gal_plain(), lv_draw_row, s);
    gal_linef(c, rows - 2, TUI_STYLE_HINT, "selected %d of %d, first row shown %d, rows visible %d",
              s->lv.selected, s->lv.count, s->lv.scroll_top, s->lv.rows_visible);
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "tui_listview_is_visible(selected) = %d",
              tui_listview_is_visible(&s->lv, s->lv.selected));
}

static const tui_statusline_hint g_lv_hints[] = {
    { "g/G", "first/last", 3 }, { "ctrl-f/b", "page", 3 }, { "m", "middle", 4 }, { "z", "reveal", 4 } };

const gal_page gal_page_listview = {
    "listview", "Lists and tables", "listview", "tui_listview_render",
    "A scrolling list: cursor, pages, first and last, an empty list.",
    g_lv_opts, 1, g_lv_hints, 4, sizeof(lv_state), lv_setup, NULL, lv_key, lv_draw, NULL, NULL };

/* ── table ───────────────────────────────────────────────────────────── */

typedef struct {
    tui_table      t;
    tui_table_col  cols[5];
    int            state;       /* 0 rows, 1 message, 2 total > count */
    int            footer;
    int            count;
} tb_state;

static const char *const g_tb_name[] = {
    "alpha.c", "beta.h", "gamma-with-a-rather-long-file-name.txt", "delta", "Árvíztűrő.md",
    "\xE4\xB8\xAD\xE6\x96\x87.txt", "zeta.c", "eta.c", "theta.h", "iota" };

static void tb_row(void *ctx, int index, tui_table_row *r) {
    (void)ctx;
    if (index % 8 == 0) {
        tui_table_row_kind(r, TUI_ROW_SECTION);
        tui_table_row_text(r, "A section row: a heading across every column");
        tui_table_row_span(r, 0, 5);
    } else if (index % 8 == 3) {
        tui_table_row_style(r, TUI_STYLE_WARNING);
        tui_table_row_mark(r, "!", TUI_STYLE_WARNING);
    } else if (index % 8 == 5) {
        tui_table_row_mark(r, "\xE2\x9C\x93", TUI_STYLE_OK);
    }
}

static void tb_cell(void *ctx, int index, int col, tui_table_cell *c) {
    char text[64];
    (void)ctx;
    switch (col) {
    case 0: tui_table_cell_put(c, g_tb_name[index % 10], gal_plain()); break;
    case 1: snprintf(text, sizeof text, "%d", (index * 7919) % 100000);
            tui_table_cell_put(c, text, gal_plain()); break;
    case 2: snprintf(text, sizeof text, "2026-%02d-%02d", index % 12 + 1, index % 28 + 1);
            tui_table_cell_put(c, text, gal_plain()); break;
    case 3: tui_table_cell_prefix(c, "\xE2\x80\xA2 ", TUI_STYLE_ACCENT);
            tui_table_cell_put(c, "/home/user/projects/very/long/path/ending.here", gal_plain()); break;
    default: tui_table_cell_put(c, index % 3 ? "ok" : "check", index % 3 ? TUI_STYLE_OK : TUI_STYLE_ERROR);
    }
}

static void tb_footer(void *ctx, int row, int col, tui_table_cell *c) {
    (void)ctx;
    (void)row;
    tui_table_cell_put(c, col == 0 ? "Total" : (col == 1 ? "12345" : ""), tui_style_attrs(TUI_ATTR_BOLD));
}

static const char *const g_tb_cols[] = { "fixed, sorted", "fit content", "cut at start", "weighted", "all" };
static const char *const g_tb_ruler[] = { "off", "ruler", "ruler, no header" };
static const char *const g_tb_marks[] = { "off", "Space marks" };
static const char *const g_tb_colors[] = { "256", "16", "8" };
static const char *const g_tb_state[] = { "rows", "message instead of rows", "total 5000, count 40" };
static const char *const g_tb_footer[] = { "none", "one footer row" };
static const gal_option g_tb_opts[] = {
    { "columns", "tui_table_col", g_tb_cols, 5 },
    { "header", "tui_table_init flags", g_tb_ruler, 3 },
    { "marks", "tui_table_toggle_mark", g_tb_marks, 2 },
    { "colors", "tui_table_set_colors", g_tb_colors, 3 },
    { "state", "tui_table_set_total", g_tb_state, 3 },
    { "footer", "tui_table_set_footer", g_tb_footer, 2 } };

static void tb_columns(tb_state *s, int mode) {
    tui_table_col c[5] = {
        { "Name", 14, 0, TUI_ALIGN_LEFT, 0, mode == 0 ? 1 : 0, TUI_COL_IDENT },
        { "Size", 8, 0, TUI_ALIGN_RIGHT, 0, mode == 0 ? -1 : 0, TUI_COL_NUMBER },
        { "Date", 10, 0, TUI_ALIGN_CENTER, 60, 0, TUI_COL_DATE },
        { "Path", 12, 1, TUI_ALIGN_LEFT, 0, 0, mode == 2 ? TUI_COL_CUT_START : 0 },
        { "State", 6, 0, TUI_ALIGN_LEFT, 70, 0, 0 } };
    if (mode == 1) {
        c[0].flags |= TUI_COL_FIT;
        c[0].weight = 30;
        c[1].flags |= TUI_COL_FIT;
    }
    if (mode == 3) c[0].weight = 2;
    memcpy(s->cols, c, sizeof c);
}

static void tb_setup(void *st, const int *v) {
    tb_state *s = st;
    tb_columns(s, v[0]);
    tui_table_model model = { tb_row, tb_cell, s };
    tui_table_init(&s->t, s->cols, 5, &model);
    s->t.flags = (v[1] == 1 ? TUI_TABLE_RULER : 0) | (v[1] == 2 ? TUI_TABLE_RULER | TUI_TABLE_NO_HEADER : 0) |
                 (v[2] ? TUI_TABLE_MARKS : 0);
    tui_table_set_colors(&s->t, v[3] == 0 ? 256 : (v[3] == 1 ? 16 : 8));
    s->state = v[4];
    s->count = v[4] == 1 ? 0 : 40;
    tui_table_set_count(&s->t, s->count);
    if (v[4] == 2) tui_table_set_total(&s->t, 5000);
    if (v[4] == 1) tui_table_set_message(&s->t, "Nothing to show: the message replaces the rows.", TUI_STYLE_WARNING);
    s->footer = v[5];
    if (v[5]) tui_table_set_footer(&s->t, 1, tb_footer, s);
}

static void tb_teardown(void *st) { tui_table_free(&((tb_state *)st)->t); }

static int tb_key(void *st, const tui_event *ev) {
    tb_state *s = st;
    if (gal_is_char(ev, 'a')) tui_table_mark_all(&s->t);
    else if (gal_is_char(ev, 'i')) tui_table_invert_marks(&s->t);
    else if (gal_is_char(ev, 'U')) tui_table_clear_marks(&s->t);
    else return tui_table_handle(&s->t, ev) ? GK_USED : GK_PASS;
    return GK_USED;
}

static void tb_draw(void *st, tui_canvas c) {
    tb_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_table_render(&s->t, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 2, tui_canvas_cols(c))),
                     gal_plain());
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "selected %d, marked %d, rows %d..%d of %d",
              tui_table_selected(&s->t), tui_table_marked_count(&s->t),
              tui_table_first_visible(&s->t), tui_table_last_visible(&s->t), s->t.total);
}

static const tui_statusline_hint g_tb_hints[] = {
    { "Space", "mark", 3 }, { "a", "mark all", 3 }, { "i", "invert", 3 }, { "U", "unmark", 3 } };

const gal_page gal_page_table = {
    "table", "Lists and tables", "table", "tui_table_render",
    "Columns, widths, sort marker, rows, sections, marks, colours, footer.",
    g_tb_opts, 6, g_tb_hints, 4, sizeof(tb_state), tb_setup, tb_teardown, tb_key, tb_draw, NULL, NULL };

/* ── tree ────────────────────────────────────────────────────────────── */

typedef struct {
    tui_tree tree;
    int      filter;
    char     done[96];
} tr_state;

static const tui_treerow g_tr_rows[] = {
    { "Hosts", 0, 3 }, { "alpha", 1, 2 }, { "web service", 2, 0 }, { "database", 2, 0 },
    { "beta", 1, 1 }, { "Árvíztűrő", 2, 0 }, { "gamma", 1, 0 },
    { "Empty branch", 0, 0 }, { "Wide \xE4\xB8\xAD\xE6\x96\x87", 0, 1 }, { "leaf below wide", 1, 0 },
    { "Deep", 0, 1 }, { "level 1", 1, 1 }, { "level 2", 2, 1 }, { "level 3", 3, 0 } };
#define N_TR_ROWS ((int)(sizeof g_tr_rows / sizeof g_tr_rows[0]))

static const char *const g_tr_counts[] = { "shown", "hidden" };
static const char *const g_tr_flags[] = { "none", "branch + Enter toggles" };
static const char *const g_tr_filter[] = { "off", "rows containing 'a'" };
static const gal_option g_tr_opts[] = {
    { "child counts", "tui_tree_show_counts", g_tr_counts, 2 },
    { "flags", "tui_tree_set_flags", g_tr_flags, 2 },
    { "filter", "tui_tree_show_matches", g_tr_filter, 2 } };

static void tr_setup(void *st, const int *v) {
    tr_state *s = st;
    tui_tree_init(&s->tree);
    tui_tree_show_counts(&s->tree, v[0] == 0);
    tui_tree_set_rows(&s->tree, g_tr_rows, N_TR_ROWS);
    if (v[1]) {
        tui_tree_set_flags(&s->tree, 7, TUI_TREE_BRANCH | TUI_TREE_ENTER_TOGGLES);
        tui_tree_set_flags(&s->tree, 0, TUI_TREE_ENTER_TOGGLES);
        tui_tree_set_flags(&s->tree, 10, TUI_TREE_ENTER_TOGGLES);
    }
    if (v[2]) {
        unsigned char match[N_TR_ROWS];
        for (int i = 0; i < N_TR_ROWS; i++) match[i] = strchr(g_tr_rows[i].id, 'a') != NULL;
        tui_tree_show_matches(&s->tree, match);
    }
    snprintf(s->done, sizeof s->done, "Enter: nothing yet");
}

static void tr_teardown(void *st) { tui_tree_free(&((tr_state *)st)->tree); }

static int tr_key(void *st, const tui_event *ev) {
    tr_state *s = st;
    if (gal_is_char(ev, 'o')) tui_tree_open_all(&s->tree);
    else if (gal_is_char(ev, 'x')) tui_tree_close_all(&s->tree);
    else if (tui_tree_handle(&s->tree, ev)) return GK_USED;
    else if (gal_is_key(ev, TUI_KEY_ENTER))
        snprintf(s->done, sizeof s->done, "Enter on %s (the program's own: opens a view)",
                 g_tr_rows[tui_tree_selected_row(&s->tree)].id);
    else return GK_PASS;
    return GK_USED;
}

static int tr_label(void *ctx, tui_canvas c, int row, int selected, tui_style base) {
    (void)ctx;
    (void)selected;
    tui_canvas_put(c, 0, 0, g_tr_rows[row].id, base);
    return (int)strlen(g_tr_rows[row].id);
}

static void tr_draw(void *st, tui_canvas c) {
    tr_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_tree_render(&s->tree, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c))),
                    gal_plain(), TUI_STYLE_SELECTION, tr_label, s);
    gal_line(c, rows - 1, s->done, TUI_STYLE_OK);
}

static const tui_statusline_hint g_tr_hints[] = {
    { "Right/l", "open", 3 }, { "Left/h", "close", 3 }, { "o", "open all", 4 }, { "x", "close all", 4 } };

const gal_page gal_page_tree = {
    "tree", "Lists and tables", "tree", "tui_tree_render",
    "A tree: depth, markers, counts, branch and leaf colours, Enter, filter.",
    g_tr_opts, 3, g_tr_hints, 4, sizeof(tr_state), tr_setup, tr_teardown, tr_key, tr_draw, NULL, NULL };

/* ── histview ────────────────────────────────────────────────────────── */

typedef struct { tui_histview h; int mode; } hv_state;

static const tui_histview_row g_hv_rows[] = {
    { 4, "2026-12-26 19:40", "alice", "update", "TUI-185", "priority", "LOW", "MEDIUM", 0, 1 },
    { 3, "2026-12-26 18:02", "bob", "revert", "TUI-184", "status", "READY", "DEVELOPMENT", 2, 1 },
    { 2, "2026-12-25 09:15", "bob", "update", "TUI-184", "status", "DEVELOPMENT", "READY", 0, 1 },
    { 1, "2026-12-24 12:00", "carol", "create", "TUI-183", "title", "", "A rather long title with \xE4\xB8\xAD\xE6\x96\x87", 0, 0 } };

static int hv_revert(void *ctx, uint64_t id, char *refusal, size_t size) {
    const hv_state *s = ctx;
    if (s->mode != 3) return 0;
    snprintf(refusal, size, "step %llu: the server refuses (changed since)", (unsigned long long)id);
    return -1;
}

static const char *const g_hv_mode[] = { "one object", "recent changes", "no rows", "revert refused" };
static const char *const g_hv_fail[] = { "read", "could not be read" };
static const gal_option g_hv_opts[] = {
    { "mode", "tui_histview_init", g_hv_mode, 4 },
    { "history", "tui_histview_set_failed", g_hv_fail, 2 } };

static void hv_setup(void *st, const int *v) {
    hv_state *s = st;
    s->mode = v[0];
    tui_histview_init(&s->h, v[0] == 1 ? TUI_HISTVIEW_RECENT : TUI_HISTVIEW_OBJECT, hv_revert, s);
    tui_histview_set_rows(&s->h, g_hv_rows, v[0] == 2 ? 0 : 4);
    tui_histview_set_failed(&s->h, v[1]);
}

static void hv_teardown(void *st) { tui_histview_free(&((hv_state *)st)->h); }

static int hv_key(void *st, const tui_event *ev) {
    hv_state *s = st;
    tui_histview_state r = tui_histview_handle(&s->h, ev);
    if (r == TUI_HISTVIEW_BACK) return GK_LEAVE;
    return GK_USED;
}

static void hv_draw(void *st, tui_canvas c) { tui_histview_render(&((hv_state *)st)->h, c); }

static const tui_statusline_hint g_hv_hints[] = { { "Enter", "revert", 4 }, { "-", "menu", 4 } };

const gal_page gal_page_histview = {
    "histview", "Lists and tables", "histview", "tui_histview_render",
    "The history of an object or the recent changes; Enter asks to revert.",
    g_hv_opts, 2, g_hv_hints, 2, sizeof(hv_state), hv_setup, hv_teardown, hv_key, hv_draw, NULL, NULL };
