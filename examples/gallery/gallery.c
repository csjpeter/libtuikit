/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: every widget of the library, live, to try by hand. */

/*
 * tuikit-gallery -- a page for every widget header of libtuikit.
 *
 * Layout (policies/tui-interface-model.md): a header bar, a tui_tree of the
 * widgets on the left, the chosen widget live on the right, one status line.
 * Enter or Tab goes into the live widget, Esc comes back to the tree; the
 * number keys switch the options of the page while the tree has the focus,
 * and the status line names the library function and the option in use.
 * ? shows the keys, Esc at the tree quits, ctrl-c quits at once.
 *
 * tuikit-gallery --list prints "header<TAB>title" for every page (the
 * completeness test reads it); it needs no terminal.
 */

#include "gallery.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM  "tuikit-gallery"
#define MIN_ROWS 24
#define MIN_COLS 80
#define TREE_COLS 28
#define MAX_TREE_ROWS 40

static const char *const g_groups[] = { "Lists and tables", "Text and documents",
                                        "Editing and forms", "Dialogs", "Menus and bars" };
#define N_GROUPS ((int)(sizeof g_groups / sizeof g_groups[0]))

typedef struct gal_app {
    tui_header     header;
    tui_statusline status;
    tui_tree       tree;
    tui_treerow    rows[MAX_TREE_ROWS];
    int            row_page[MAX_TREE_ROWS];   /* page index of a tree row, -1: a group */
    int            nrows;
    const gal_page *page;                     /* the page shown, NULL: the welcome text */
    void          *state;
    int            values[GAL_MAX_OPTS];
    int            live;                      /* the widget has the keys */
    char           note[64];                  /* the function and option in use */
    tui_statusline_hint live_hints[GAL_MAX_OPTS + 12]; /* the hints of the widget, and Esc */
    tui_dialog     help;
    int            help_open;
    int            rows_px, cols_px;
} gal_app;

static const tui_statusline_hint g_tree_hints[] = {
    { "Enter", "widget", 5 }, { "1-6", "option", 4 }, { "Esc", "quit", 2 },
};
static const char *const g_help_keys[] = {
    "j, k, \xE2\x86\x93, \xE2\x86\x91", "move in the tree",
    "Right, l, Left, h",               "open or close a group",
    "Enter, Tab",                      "go into the live widget (a group: open or close)",
    "1 .. 6",                          "switch the option of that number, live",
    "Esc (in the widget)",             "back to the tree",
    "?",                               "this help",
    "Esc (in the tree)",               "quit",
    "ctrl-c",                          "quit at once",
    "ctrl-z",                          "suspend",
};

/* ── The tree of the pages ───────────────────────────────────────────── */

static void add_row(gal_app *a, const char *id, int depth, int children, int page) {
    a->rows[a->nrows] = (tui_treerow){ id, depth, children };
    a->row_page[a->nrows++] = page;
}

static int count_group(const char *group) {
    int n = 0;
    for (int i = 0; i < gal_page_count(); i++) n += strcmp(gal_page_at(i)->group, group) == 0;
    return n;
}

static int build_tree(gal_app *a) {
    for (int g = 0; g < N_GROUPS; g++) {
        add_row(a, g_groups[g], 0, count_group(g_groups[g]), -1);
        for (int i = 0; i < gal_page_count(); i++)
            if (strcmp(gal_page_at(i)->group, g_groups[g]) == 0)
                add_row(a, gal_page_at(i)->title, 1, 0, i);
    }
    tui_tree_init(&a->tree);
    tui_tree_show_counts(&a->tree, 1);
    if (tui_tree_set_rows(&a->tree, a->rows, a->nrows) != 0) return -1;
    for (int r = 0; r < a->nrows; r++)
        if (a->row_page[r] < 0) tui_tree_set_flags(&a->tree, r, TUI_TREE_ENTER_TOGGLES);
    return 0;
}

/* ── The page shown ──────────────────────────────────────────────────── */

static void set_note(gal_app *a, const char *func, const char *what) {
    if (what) snprintf(a->note, sizeof a->note, "%s: %s", func, what);
    else snprintf(a->note, sizeof a->note, "%s", func);
}

static void page_close(gal_app *a) {
    if (!a->page) return;
    if (a->page->teardown) a->page->teardown(a->state);
    free(a->state);
    a->state = NULL;
    a->page = NULL;
    a->live = 0;
}

static void page_open(gal_app *a, const gal_page *p) {
    page_close(a);
    memset(a->values, 0, sizeof a->values);
    a->state = calloc(1, p->state_size ? p->state_size : 1);
    if (!a->state) return;
    a->page = p;
    if (p->setup) p->setup(a->state, a->values);
    set_note(a, p->func, NULL);
}

static void option_cycle(gal_app *a, int i) {
    const gal_page *p = a->page;
    if (!p || i >= p->nopts) return;
    const gal_option *o = &p->opts[i];
    a->values[i] = (a->values[i] + 1) % o->nvalues;
    if (p->teardown) p->teardown(a->state);
    memset(a->state, 0, p->state_size);
    if (p->setup) p->setup(a->state, a->values);
    char what[48];
    snprintf(what, sizeof what, "%s = %s", o->name, o->values[a->values[i]]);
    set_note(a, o->func, what);
}

/* The tree's cursor decides the page; a group shows the welcome text. */
static void follow_cursor(gal_app *a) {
    int row = tui_tree_selected_row(&a->tree);
    int pg = row >= 0 ? a->row_page[row] : -1;
    const gal_page *want = pg >= 0 ? gal_page_at(pg) : NULL;
    if (want == a->page) return;
    if (want) page_open(a, want);
    else {
        page_close(a);
        set_note(a, "tui_tree_handle", NULL);
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static int draw_row_label(void *ctx, tui_canvas c, int row, int selected, tui_style base) {
    const gal_app *a = ctx;
    (void)selected;
    tui_canvas_put(c, 0, 0, a->rows[row].id, base);
    return (int)strlen(a->rows[row].id);
}

static void draw_welcome(tui_canvas c) {
    static const char *const lines[] = {
        "Every widget of libtuikit, live, with every",
        "feature of it, to try by hand.",
        "",
        "Open a group (Enter or Right), pick a widget;",
        "Enter or Tab goes into it, Esc comes back.",
        "",
        "While the tree has the focus the keys 1 .. 6",
        "switch the options of the page.  The right end",
        "of the bottom line names the library function",
        "and the option in use, so a remark can point",
        "at it.",
    };
    for (int i = 0; i < (int)(sizeof lines / sizeof lines[0]); i++) gal_line(c, i, lines[i], gal_plain());
    gal_line(c, 12, "? lists the keys.  Esc at the tree quits.", TUI_STYLE_HINT);
}

/* Puts @p text on at most two rows, broken at a space. */
static void put_wrapped(tui_canvas c, int row, const char *text, tui_style st) {
    int cols = tui_canvas_cols(c), len = (int)strlen(text), cut = len;
    if (len > cols) {
        cut = cols;
        while (cut > 0 && text[cut] != ' ') cut--;
        if (cut == 0) cut = cols;
    }
    char first[160];
    snprintf(first, sizeof first, "%.*s", cut, text);
    tui_canvas_put(c, row, 0, first, st);
    if (cut < len) tui_canvas_put(c, row + 1, 0, text + cut + (text[cut] == ' '), st);
}

/* The options as "1 name=value" items, filled into two rows. */
static void draw_options(const gal_app *a, tui_canvas c) {
    const gal_page *p = a->page;
    int cols = tui_canvas_cols(c), row = 2, used = 0;
    put_wrapped(c, 0, p->intro, gal_plain());
    for (int i = 0; i < p->nopts; i++) {
        char item[96];
        int n = snprintf(item, sizeof item, "%d %s=%s", i + 1, p->opts[i].name, p->opts[i].values[a->values[i]]);
        if (used > 0 && used + 3 + n > cols) {
            row++;
            used = 0;
        }
        if (row > 3) break;
        tui_canvas_put(c, row, used ? used + 3 : 0, item, TUI_STYLE_HINT);
        used += (used ? 3 : 0) + n;
    }
}

static void draw_right(gal_app *a, tui_canvas all, tui_rect r) {
    char title[96];
    if (a->page) snprintf(title, sizeof title, "%s  (%s.h)", a->page->title, a->page->header);
    else snprintf(title, sizeof title, "tuikit-gallery");
    tui_canvas_box(all, r, title, a->live ? TUI_STYLE_ACCENT : gal_plain());
    tui_canvas in = tui_canvas_sub(all, tui_rect_inset(r, 1));
    if (!a->page) {
        draw_welcome(in);
        return;
    }
    draw_options(a, in);
    tui_canvas body = tui_canvas_sub(in, tui_rect_make(5, 0, tui_canvas_rows(in) - 5,
                                                       tui_canvas_cols(in)));
    a->page->draw(a->state, body);
}

static void set_hints(gal_app *a) {
    if (!a->live || !a->page) {
        tui_statusline_set_hints(&a->status, g_tree_hints, 3);
        return;
    }
    int n = 0;
    for (int i = 0; i < a->page->nhints && n < 10; i++) a->live_hints[n++] = a->page->hints[i];
    a->live_hints[n++] = (tui_statusline_hint){ "Esc", "tree", 9 };
    tui_statusline_set_hints(&a->status, a->live_hints, n);
}

static void draw_frame(gal_app *a, tui_canvas all) {
    int rows = a->rows_px, cols = a->cols_px;
    tui_header_set_left(&a->header, a->page ? a->page->title : "widgets");
    tui_header_render(&a->header, tui_canvas_sub(all, tui_rect_make(0, 0, 1, cols)));
    tui_rect left, right;
    tui_rect_split_h(tui_rect_make(1, 0, rows - 2, cols), TREE_COLS, &left, &right);
    tui_canvas_box(all, left, "Widgets", a->live ? gal_plain() : TUI_STYLE_ACCENT);
    tui_tree_render(&a->tree, tui_canvas_sub(all, tui_rect_inset(left, 1)), gal_plain(),
                    TUI_STYLE_SELECTION, draw_row_label, a);
    draw_right(a, all, right);
    set_hints(a);
    tui_statusline_set_position(&a->status, a->note);
    tui_statusline_render(&a->status, tui_canvas_sub(all, tui_rect_make(rows - 1, 0, 1, cols)));
}

static void draw_too_small(const gal_app *a, tui_canvas all) {
    char line[96];
    snprintf(line, sizeof line, "The terminal is %dx%d; " PROGRAM " needs %dx%d.", a->cols_px,
             a->rows_px, MIN_COLS, MIN_ROWS);
    int mid = a->rows_px / 2 > 0 ? a->rows_px / 2 - 1 : 0;
    tui_canvas_put_aligned(all, mid, "Terminal too small", TUI_ALIGN_CENTER, TUI_STYLE_ERROR);
    tui_canvas_put_aligned(all, mid + 1, line, TUI_ALIGN_CENTER, gal_plain());
}

static void draw(gal_app *a, tui_screen *scr) {
    tui_canvas all = tui_canvas_of(scr);
    tui_canvas_clear(all, gal_plain());
    tui_screen_set_cursor(scr, 0, 0, 0);
    if (a->rows_px < MIN_ROWS || a->cols_px < MIN_COLS) draw_too_small(a, all);
    else draw_frame(a, all);
    if (a->help_open) tui_dialog_render(&a->help, all);
}

/* ── Keys ────────────────────────────────────────────────────────────── */

static void open_help(gal_app *a) {
    tui_dialog_help(&a->help, "Gallery keys", g_help_keys,
                    (int)(sizeof g_help_keys / sizeof g_help_keys[0] / 2));
    a->help_open = 1;
}

static void tree_enter(gal_app *a) {
    if (a->page) a->live = 1;
}

/* The index of the option a key switches: "1" .. "6" are 0 .. 5, else -1. */
static int option_of_key(const tui_event *ev) {
    int plain_char = ev->type == TUI_EV_KEY && ev->key == TUI_KEY_CHAR && ev->mods == 0;
    return plain_char && ev->cp >= '1' && ev->cp <= '6' ? (int)(ev->cp - '1') : -1;
}

/* A key with the tree focused; 1 quits. */
static int tree_key(gal_app *a, const tui_event *ev) {
    if (gal_is_key(ev, TUI_KEY_ESC)) return 1;
    if (gal_is_char(ev, '?')) open_help(a);
    else if (gal_is_key(ev, TUI_KEY_TAB)) tree_enter(a);
    else if (option_of_key(ev) >= 0) option_cycle(a, option_of_key(ev));
    else if (tui_tree_handle(&a->tree, ev)) follow_cursor(a);
    else if (gal_is_key(ev, TUI_KEY_ENTER)) tree_enter(a);
    return 0;
}

static void live_key(gal_app *a, const tui_event *ev) {
    int used = a->page->key(a->state, ev);
    if (used == GK_LEAVE || (used == GK_PASS && gal_is_key(ev, TUI_KEY_ESC))) a->live = 0;
    else if (used == GK_PASS && gal_is_char(ev, '?')) open_help(a);
}

/* One key; 1 when the program should end. */
static int handle_key(gal_app *a, const tui_event *ev) {
    if (TUI_EV_IS_CTRL(ev, 'c')) return 1;
    if (TUI_EV_IS_CTRL(ev, 'z')) {
        raise(SIGTSTP);
        return 0;
    }
    if (a->rows_px < MIN_ROWS || a->cols_px < MIN_COLS) return gal_is_key(ev, TUI_KEY_ESC);
    if (a->help_open) {
        if (tui_dialog_handle(&a->help, ev) != TUI_DIALOG_OPEN) {
            tui_dialog_free(&a->help);
            a->help_open = 0;
        }
        return 0;
    }
    if (!a->live) return tree_key(a, ev);
    live_key(a, ev);
    return 0;
}

/* ── The loop ────────────────────────────────────────────────────────── */

static int run_events(gal_app *a, tui_term *t, tui_screen *scr) {
    tui_buf out;
    tui_buf_init(&out);
    int rc = 0;
    for (int quit = 0; !quit;) {
        draw(a, scr);
        tui_screen_render(scr, &out);
        if (tui_term_flush_buf(t, &out) != 0) {
            rc = 1;
            break;
        }
        struct pollfd pfd = { a->page && a->page->watch_fd ? a->page->watch_fd(a->state) : -1,
                              POLLIN, 0 };
        tui_event ev;
        if (tui_term_wait(t, -1, &pfd, 1, &ev) < 0) {
            rc = 1;
            break;
        }
        if (ev.type == TUI_EV_RESIZE) {
            a->rows_px = ev.rows;
            a->cols_px = ev.cols;
            tui_screen_resize(scr, ev.rows, ev.cols);
        } else if (ev.type == TUI_EV_FD && a->page && a->page->ready) {
            a->page->ready(a->state);
        } else if (ev.type == TUI_EV_HANGUP) {
            quit = 1;
        } else if (ev.type == TUI_EV_KEY || ev.type == TUI_EV_PASTE) {
            quit = handle_key(a, &ev);
        }
    }
    tui_buf_free(&out);
    return rc;
}

static int run(gal_app *a) {
    tui_term_opts o;
    tui_term_opts_init(&o);
    o.flags |= TUI_TERM_PASTE;
    tui_term *t = tui_term_open(&o);
    if (!t) {
        perror(PROGRAM ": terminal");
        return 1;
    }
    if (tui_term_size(t, &a->rows_px, &a->cols_px) != 0) {
        a->rows_px = MIN_ROWS;
        a->cols_px = MIN_COLS;
    }
    tui_screen *scr = tui_screen_new(a->rows_px, a->cols_px);
    int rc = scr ? run_events(a, t, scr) : 1;
    tui_screen_free(scr);
    tui_term_close(t);
    return rc;
}

static int list_pages(void) {
    for (int i = 0; i < gal_page_count(); i++)
        printf("%s\t%s\n", gal_page_at(i)->header, gal_page_at(i)->title);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--list") == 0) return list_pages();
    if (argc != 1) {
        fprintf(stderr, "usage: " PROGRAM " [--list]\n");
        return 2;
    }
    if (tui_scheme_init() != 0 && tui_scheme_diagnostic())
        fprintf(stderr, PROGRAM ": colour scheme: %s\n", tui_scheme_diagnostic());
    gal_app a;
    memset(&a, 0, sizeof a);
    tui_header_init(&a.header);
    tui_header_set_right(&a.header, PROGRAM);
    tui_statusline_init(&a.status);
    tui_statusline_set_help(&a.status, "?", "help");
    if (build_tree(&a) != 0) return 1;
    follow_cursor(&a);
    set_note(&a, "tui_tree_handle", NULL);
    int rc = run(&a);
    page_close(&a);
    if (a.help_open) tui_dialog_free(&a.help);
    tui_tree_free(&a.tree);
    tui_statusline_free(&a.status);
    return rc;
}
