/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the pages of the menus and bars (menu, tabrow, header, statusline, scheme). */

#include "gallery.h"

#include <stdio.h>
#include <string.h>

/* ── menu ────────────────────────────────────────────────────────────── */

typedef struct {
    tui_menu       m;
    tui_menu_entry e[5];
    char           said[96];
} mn_state;

static const char *const g_mn_counts[] = { "no counts", "counts", "counts and attention" };
static const char *const g_mn_desc[] = { "no descriptions", "descriptions" };
static const char *const g_mn_log[] = { "no log counts", "Log with 3 warnings and 1 error" };
static const gal_option g_mn_opts[] = {
    { "counts", "tui_menu_entry.count", g_mn_counts, 3 },
    { "descriptions", "tui_menu_entry.description", g_mn_desc, 2 },
    { "log entry", "tui_menu_set_log_counts", g_mn_log, 2 } };

static void mn_setup(void *st, const int *v) {
    static const char *const names[] = { "Work", "Issues", "Agents", "Log", "Settings" };
    static const char *const descs[] = { "the agents' tmux sessions", "tickets and their states",
                                         "what each agent is doing now, in two lines of words",
                                         "events and their acknowledgement", "the configuration of the program" };
    mn_state *s = st;
    for (int i = 0; i < 5; i++) {
        s->e[i] = (tui_menu_entry){ names[i], v[0] ? (i + 1) * 3 : -1, v[0] == 2 && i % 2 == 0 ? i + 1 : 0,
                                    v[1] ? descs[i] : NULL };
    }
    tui_menu_set(&s->m, s->e, 5, 0);
    if (v[2]) tui_menu_set_log_counts(&s->m, 3, 3, 1);
    snprintf(s->said, sizeof s->said, "Enter or a number key opens an entry.");
}

static int mn_key(void *st, const tui_event *ev) {
    mn_state *s = st;
    tui_menu_result r = tui_menu_handle(&s->m, ev);
    if (r == TUI_MENU_IGNORED) return GK_PASS;
    if (r == TUI_MENU_ACTIVATED)
        snprintf(s->said, sizeof s->said, "opened: %s", s->e[tui_menu_selected(&s->m)].label);
    return GK_USED;
}

static void mn_draw(void *st, tui_canvas c) {
    mn_state *s = st;
    int rows = tui_canvas_rows(c);
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    tui_menu_render(&s->m, tui_canvas_sub(c, tui_rect_make(1, 0, rows - 1, tui_canvas_cols(c))));
}

static const tui_statusline_hint g_mn_hints[] = { { "1-5", "entry", 4 } };

const gal_page gal_page_menu = {
    "menu", "Menus and bars", "menu", "tui_menu_render",
    "The main menu: number keys, live counts, attention, descriptions, log counts.",
    g_mn_opts, 3, g_mn_hints, 1, sizeof(mn_state), mn_setup, NULL, mn_key, mn_draw, NULL, NULL };

/* ── tabrow ──────────────────────────────────────────────────────────── */

typedef struct { tui_tabrow tr; } tb_state;

static const char *const g_tr_short[] = { "Overview", "Details", "History" };
static const char *const g_tr_many[] = { "Overview", "Details", "History", "Comments", "Links", "Attachments",
                                         "Members", "Settings", "Audit", "Hooks", "Labels", "Releases" };
static const char *const g_tr_tabs[] = { "3 tabs", "12 tabs, windowed", "wide labels" };
static const char *const g_tr_wide[] = { "\xE4\xB8\xAD\xE6\x96\x87", "\xC3\xA1rv\xC3\xADzt\xC5\xB1r\xC5\x91", "Third" };
static const char *const g_tr_nums[] = { "numbered", "unnumbered" };
static const gal_option g_tr_opts[] = {
    { "tabs", "tui_tabrow_set", g_tr_tabs, 3 }, { "numbers", "tui_tabrow_set_numbers", g_tr_nums, 2 } };

static void tr_setup(void *st, const int *v) {
    tb_state *s = st;
    tui_tabrow_init(&s->tr);
    if (v[0] == 0) tui_tabrow_set(&s->tr, g_tr_short, 3, 0);
    else if (v[0] == 1) tui_tabrow_set(&s->tr, g_tr_many, 12, 0);
    else tui_tabrow_set(&s->tr, g_tr_wide, 3, 1);
    tui_tabrow_set_numbers(&s->tr, v[1] == 0);
}

static int tr_key(void *st, const tui_event *ev) {
    tb_state *s = st;
    if (gal_is_char(ev, 'f')) tui_tabrow_set_active(&s->tr, 0);
    else return tui_tabrow_handle(&s->tr, ev) == TUI_TABROW_CHANGED ? GK_USED : GK_PASS;
    return GK_USED;
}

static void tr_draw(void *st, tui_canvas c) {
    tb_state *s = st;
    char line[160];
    tui_tabrow_render(&s->tr, tui_canvas_sub(c, tui_rect_make(0, 0, 1, tui_canvas_cols(c))));
    gal_linef(c, 2, TUI_STYLE_OK, "view of tab %d of %d", tui_tabrow_active(&s->tr) + 1, tui_tabrow_count(&s->tr));
    tui_tabrow_format(&s->tr, tui_canvas_cols(c), line, sizeof line);
    gal_linef(c, 4, TUI_STYLE_HINT, "tui_tabrow_format: \"%.100s\"", line);
}

static const tui_statusline_hint g_tr_hints[] = { { "Tab", "next tab", 4 }, { "1-9", "tab", 4 }, { "f", "first", 3 } };

const gal_page gal_page_tabrow = {
    "tabrow", "Menus and bars", "tabrow", "tui_tabrow_render",
    "The tab row of a detail view: active tab, number keys, a window over many tabs.",
    g_tr_opts, 2, g_tr_hints, 3, sizeof(tb_state), tr_setup, NULL, tr_key, tr_draw, NULL, NULL };

/* ── header ──────────────────────────────────────────────────────────── */

typedef struct { tui_header h; int notice_kind; } hd_state;

static const char *const g_hd_notice[] = { "none", "plain text", "role ok", "role error", "role warning",
                                           "role progress", "own style", "standing warning" };
static const char *const g_hd_left[] = { "short", "very long, clipped before the name" };
static const gal_option g_hd_opts[] = {
    { "notice", "tui_header_set_notice_role", g_hd_notice, 8 },
    { "left text", "tui_header_set_left", g_hd_left, 2 } };

static void hd_setup(void *st, const int *v) {
    hd_state *s = st;
    tui_header_init(&s->h);
    tui_header_set_left(&s->h, v[1] ? "Inbox \xC2\xB7 a very long place name that has to be clipped to make room for the notice"
                                    : "Inbox \xC2\xB7 4 messages");
    tui_header_set_right(&s->h, "tuikit-gallery");
    switch (v[0]) {
    case 1: tui_header_set_notice(&s->h, "Refreshing...", TUI_STYLE_DEFAULT); break;
    case 2: tui_header_set_notice_role(&s->h, "Saved", TUI_ROLE_OK); break;
    case 3: tui_header_set_notice_role(&s->h, "cannot reach server", TUI_ROLE_ERROR); break;
    case 4: tui_header_set_notice_role(&s->h, "limit near", TUI_ROLE_WARNING); break;
    case 5: tui_header_set_notice_role(&s->h, "Syncing...", TUI_ROLE_PROGRESS); break;
    case 6: tui_header_set_notice(&s->h, "own style", tui_style_make(TUI_BRIGHT_MAGENTA, TUI_COLOR_DEFAULT, TUI_ATTR_BOLD)); break;
    case 7: tui_header_set_warning(&s->h, "disk nearly full"); break;
    default: break;
    }
}

static int hd_key(void *st, const tui_event *ev) {
    hd_state *s = st;
    if (gal_is_char(ev, 'w')) tui_header_set_warning(&s->h, "standing warning");
    else if (gal_is_char(ev, 'c')) tui_header_clear_warning(&s->h);
    else if (gal_is_char(ev, 'n')) tui_header_set_notice(&s->h, "a plain notice", TUI_STYLE_DEFAULT);
    else return tui_header_handle(&s->h, ev) == TUI_HEADER_CHANGED ? GK_USED : GK_PASS;
    return GK_USED;
}

static void hd_draw(void *st, tui_canvas c) {
    hd_state *s = st;
    char line[200];
    tui_header_render(&s->h, tui_canvas_sub(c, tui_rect_make(0, 0, 1, tui_canvas_cols(c))));
    gal_linef(c, 2, TUI_STYLE_HINT, "notice: \"%s\"; a standing warning is active: %d", tui_header_notice(&s->h),
              tui_header_warning_active(&s->h));
    gal_line(c, 3, "A plain notice clears on the next key; a standing one stays.", TUI_STYLE_HINT);
    tui_header_format(&s->h, 50, line, sizeof line);
    gal_linef(c, 5, gal_plain(), "tui_header_format at 50 columns:");
    gal_linef(c, 6, gal_plain(), "\"%.150s\"", line);
}

static const tui_statusline_hint g_hd_hints[] = { { "n", "plain notice", 4 }, { "w", "warning", 4 }, { "c", "clear", 4 } };

const gal_page gal_page_header = {
    "header", "Menus and bars", "header", "tui_header_render",
    "The header bar: where we are, the program name, a notice by role, a standing warning.",
    g_hd_opts, 2, g_hd_hints, 3, sizeof(hd_state), hd_setup, NULL, hd_key, hd_draw, NULL, NULL };

/* ── statusline ──────────────────────────────────────────────────────── */

typedef struct {
    tui_statusline sl;
    char           said[200];
    int            cur;
} sb_state;

static const tui_statusline_hint g_sb_few[] = { { "Enter", "open", 5 }, { "/", "search", 4 }, { "j/k", "move", 3 } };
static const tui_statusline_hint g_sb_many[] = {
    { "Enter", "open", 9 }, { "/", "search", 8 }, { "n", "new", 7 }, { "e", "edit", 6 }, { "d", "delete", 5 },
    { "t", "move", 4 }, { "m", "message", 4 }, { "r", "reload", 3 }, { "*", "star", 3 }, { "U", "unmark", 2 },
    { "Space", "mark", 2 }, { "-", "menu", 1 } };
static const char *const g_sb_hints[] = { "3 hints", "12 hints, the low priority ones drop" };
static const char *const g_sb_pos[] = { "none", "text", "index 3/48" };
static const gal_option g_sb_opts[] = {
    { "hints", "tui_statusline_set_hints", g_sb_hints, 2 },
    { "position", "tui_statusline_set_position", g_sb_pos, 3 } };

static void sb_setup(void *st, const int *v) {
    sb_state *s = st;
    tui_statusline_init(&s->sl);
    tui_statusline_set_help(&s->sl, "?", "help");
    if (v[0]) tui_statusline_set_hints(&s->sl, g_sb_many, 12);
    else tui_statusline_set_hints(&s->sl, g_sb_few, 3);
    if (v[1] == 1) tui_statusline_set_position(&s->sl, "line 12, col 4");
    if (v[1] == 2) tui_statusline_set_position_index(&s->sl, 3, 48);
    snprintf(s->said, sizeof s->said, "Press / for the prompt of the line.");
}

static void sb_teardown(void *st) { tui_statusline_free(&((sb_state *)st)->sl); }

static int sb_key(void *st, const tui_event *ev) {
    sb_state *s = st;
    if (!tui_statusline_prompt_active(&s->sl)) {
        if (!gal_is_char(ev, '/')) return GK_PASS;
        tui_statusline_begin_prompt(&s->sl, "Search:", "");
        return GK_USED;
    }
    tui_statusline_result r = tui_statusline_handle(&s->sl, ev);
    if (r == TUI_STATUSLINE_ACCEPT) snprintf(s->said, sizeof s->said, "accepted: \"%.150s\"", tui_statusline_prompt_text(&s->sl));
    if (r == TUI_STATUSLINE_CANCEL) snprintf(s->said, sizeof s->said, "the prompt was cancelled");
    return GK_USED;
}

static void sb_draw(void *st, tui_canvas c) {
    sb_state *s = st;
    int rows = tui_canvas_rows(c), cols = tui_canvas_cols(c);
    char line[200];
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    gal_linef(c, 2, TUI_STYLE_HINT, "%d hints, %d fit in %d columns", tui_statusline_hint_count(&s->sl),
              tui_statusline_hints_fit(&s->sl, cols), cols);
    tui_statusline_format(&s->sl, cols, line, sizeof line);
    gal_line(c, 3, "tui_statusline_format:", gal_plain());
    gal_linef(c, 4, gal_plain(), "\"%.150s\"", line);
    tui_statusline_render(&s->sl, tui_canvas_sub(c, tui_rect_make(rows - 1, 0, 1, cols)));
}

static const tui_statusline_hint g_sb_page_hints[] = { { "/", "prompt", 4 } };

const gal_page gal_page_statusline = {
    "statusline", "Menus and bars", "statusline", "tui_statusline_render",
    "The bottom line: key hints by priority, the help key, a position, a prompt.",
    g_sb_opts, 2, g_sb_page_hints, 1, sizeof(sb_state), sb_setup, sb_teardown, sb_key, sb_draw, NULL, NULL };

/* ── scheme ──────────────────────────────────────────────────────────── */

typedef struct {
    tui_listview lv;
    tui_scheme   own;
    int          source, colors;
    tui_scheme_report rep;
    int          problems;
} sc_state;

static const char *const g_sc_source[] = { "active scheme", "built-in palette", "parsed text (tui_scheme_parse)" };
static const char *const g_sc_colors[] = { "as defined", "reduced to 256", "reduced to 16", "reduced to 8" };
static const gal_option g_sc_opts[] = {
    { "source", "tui_scheme_parse", g_sc_source, 3 },
    { "colours", "tui_color_reduce", g_sc_colors, 4 } };

static void sc_setup(void *st, const int *v) {
    sc_state *s = st;
    tui_listview_init(&s->lv);
    tui_listview_set_count(&s->lv, TUI_ROLE_COUNT);
    s->source = v[0];
    s->colors = v[1];
    tui_scheme_defaults(&s->own);
    if (v[0] == 2)
        s->problems = tui_scheme_parse(&s->own, "accent = bright-red - bold\nok = 46 - underline\nbogus = x y z\n",
                                       "gallery", &s->rep);
}

static tui_style sc_style(const sc_state *s, int role) {
    tui_style st = s->source == 0 ? tui_scheme_style((tui_role)role)
                 : (s->source == 1 ? tui_scheme_builtin((tui_role)role) : s->own.styles[role]);
    static const int depth[] = { 0, 256, 16, 8 };
    if (depth[s->colors]) {
        st.fg = tui_color_reduce(st.fg, depth[s->colors]);
        st.bg = tui_color_reduce(st.bg, depth[s->colors]);
    }
    return st;
}

static void sc_row(void *ctx, tui_canvas row, int index, int selected) {
    const sc_state *s = ctx;
    char name[40];
    snprintf(name, sizeof name, "%c %-18s", selected ? '>' : ' ', tui_role_name((tui_role)index));
    tui_canvas_put(row, 0, 0, name, gal_plain());
    tui_canvas_put(row, 0, 21, " The sample text of this role ", sc_style(s, index));
}

static int sc_key(void *st, const tui_event *ev) {
    return tui_listview_handle(&((sc_state *)st)->lv, ev) ? GK_USED : GK_PASS;
}

static void sc_draw(void *st, tui_canvas c) {
    sc_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_listview_render(&s->lv, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c))), gal_plain(),
                        sc_row, s);
    if (s->source == 2) gal_linef(c, rows - 1, TUI_STYLE_WARNING, "%d problem(s): %.40s", s->problems, s->rep.first);
    else gal_linef(c, rows - 1, TUI_STYLE_HINT, "scheme: %s", tui_scheme_diagnostic() ? tui_scheme_diagnostic() : "no problem");
}

const gal_page gal_page_scheme = {
    "scheme", "Menus and bars", "scheme", "tui_scheme_style",
    "The palette: every role's colour, the built-in one, a parsed text, fewer colours.",
    g_sc_opts, 2, NULL, 0, sizeof(sc_state), sc_setup, NULL, sc_key, sc_draw, NULL, NULL };
