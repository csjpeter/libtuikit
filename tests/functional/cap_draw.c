/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-16 */
/* Capability tests: tui_screen, rectangles and tui_canvas drawing. */

#include "cap_common.h"

#include <sys/stat.h>

static void cap_screen(void) {
    tui_screen *s = tui_screen_new(4, 20);
    CHECK(s != NULL, "new");
    CHECK_INT(tui_screen_rows(s), 4, "rows");
    CHECK_INT(tui_screen_cols(s), 20, "cols");
    CHECK_INT(tui_screen_rows(NULL), 0, "rows of NULL");
    CHECK_INT(tui_screen_cols(NULL), 0, "cols of NULL");

    tui_screen_clear(s, TUI_STYLE_DEFAULT);
    CHECK_INT(tui_screen_put(s, 0, 0, 20, "hello", TUI_STYLE_DEFAULT), 5, "put returns columns");
    CHECK_INT(tui_screen_put(s, 1, 0, 3, "abcdef", TUI_STYLE_DEFAULT), 3, "put honours max_cols");
    tui_screen_fill(s, 2, 2, 4, '#', TUI_STYLE_ERROR);
    tui_screen_set_cursor(s, 3, 7, 1);

    tui_buf b;
    tui_buf_init(&b);
    long n = tui_screen_render(s, &b);
    CHECK(n > 0 && (size_t)n == b.len, "render returns the bytes appended");
    CHECK_HAS(b.data, "hello", "text is rendered");
    CHECK_HAS(b.data, "abc", "clipped text");
    CHECK(strstr(b.data, "abcd") == NULL, "clipped text stops at max_cols");
    CHECK_HAS(b.data, "####", "fill");
    CHECK_HAS(b.data, "\x1b[0;1;31m", "fill is bold red");
    CHECK_HAS(b.data, "\x1b[?25h", "cursor shown");
    tui_buf_reset(&b);
    CHECK_INT(tui_screen_render(s, &b), 0, "an unchanged screen renders nothing");

    tui_screen_set_cursor(s, 3, 7, 0);
    tui_buf_reset(&b);
    (void)tui_screen_render(s, &b);
    CHECK_HAS(b.data, "\x1b[?25l", "cursor hidden");

    tui_screen_invalidate(s);
    tui_buf_reset(&b);
    CHECK(tui_screen_render(s, &b) > 0, "invalidate redraws everything");
    CHECK_HAS(b.data, "hello", "again");

    tui_screen_set_sync(s, 1);
    tui_screen_put(s, 0, 0, 20, "HELLO", TUI_STYLE_DEFAULT);
    tui_buf_reset(&b);
    (void)tui_screen_render(s, &b);
    CHECK_HAS(b.data, "\x1b[?2026h", "synchronized update begins");
    CHECK_HAS(b.data, "\x1b[?2026l", "synchronized update ends");
    tui_screen_set_sync(s, 0);
    tui_screen_put(s, 0, 0, 20, "hello", TUI_STYLE_DEFAULT);
    tui_buf_reset(&b);
    (void)tui_screen_render(s, &b);
    CHECK(strstr(b.data, "\x1b[?2026h") == NULL, "no synchronized update when off");

    CHECK_INT(tui_screen_resize(s, 6, 30), 0, "resize");
    CHECK_INT(tui_screen_rows(s), 6, "new rows");
    CHECK_INT(tui_screen_cols(s), 30, "new cols");
    tui_buf_free(&b);
    tui_screen_free(s);
    tui_screen_free(NULL);
}

static void cap_rect(void) {
    tui_rect r = tui_rect_make(2, 3, 10, 40), a, b;
    CHECK(!tui_rect_is_empty(r), "not empty");
    CHECK(tui_rect_is_empty(tui_rect_make(0, 0, 0, 5)), "empty");

    tui_rect_split_h(r, 10, &a, &b);
    CHECK_INT(a.cols, 10, "left cols");
    CHECK_INT(b.cols, 30, "right cols");
    CHECK_INT(b.col, 13, "right col");
    tui_rect_split_h(r, -15, &a, &b);
    CHECK_INT(b.cols, 15, "negative counts from the right");
    CHECK_INT(a.cols, 25, "left of that");
    tui_rect_split_h(r, 5, NULL, &b);
    CHECK_INT(b.cols, 35, "NULL output allowed");

    tui_rect_split_v(r, 3, &a, &b);
    CHECK_INT(a.rows, 3, "top rows");
    CHECK_INT(b.rows, 7, "bottom rows");
    CHECK_INT(b.row, 5, "bottom row");
    tui_rect_split_v(r, -2, &a, &b);
    CHECK_INT(b.rows, 2, "negative counts from the bottom");

    tui_rect in = tui_rect_inset(r, 1);
    CHECK_INT(in.row, 3, "inset row");
    CHECK_INT(in.col, 4, "inset col");
    CHECK_INT(in.rows, 8, "inset rows");
    CHECK_INT(in.cols, 38, "inset cols");
    CHECK(tui_rect_is_empty(tui_rect_inset(r, 50)), "inset never below empty");

    tui_rect c = tui_rect_center(tui_rect_make(0, 0, 10, 20), 4, 10);
    CHECK_INT(c.row, 3, "centre row");
    CHECK_INT(c.col, 5, "centre col");
    c = tui_rect_center(tui_rect_make(0, 0, 4, 6), 10, 20);
    CHECK_INT(c.rows, 4, "at most the rectangle: rows");
    CHECK_INT(c.cols, 6, "at most the rectangle: cols");

    tui_rect x = tui_rect_intersect(tui_rect_make(0, 0, 5, 5), tui_rect_make(3, 3, 5, 5));
    CHECK_INT(x.row, 3, "intersection row");
    CHECK_INT(x.rows, 2, "intersection rows");
    CHECK_INT(x.cols, 2, "intersection cols");
    CHECK(tui_rect_is_empty(tui_rect_intersect(tui_rect_make(0, 0, 2, 2),
                                               tui_rect_make(5, 5, 2, 2))),
          "disjoint is empty");
}

static void cap_style(void) {
    tui_style a = tui_style_make(TUI_RED, TUI_BLUE, TUI_ATTR_BOLD);
    CHECK(a.fg == TUI_RED && a.bg == TUI_BLUE && a.attrs == TUI_ATTR_BOLD, "style_make");
    tui_style b = tui_style_attrs(TUI_ATTR_UNDERLINE);
    CHECK(b.fg == TUI_COLOR_DEFAULT && b.bg == TUI_COLOR_DEFAULT && b.attrs == TUI_ATTR_UNDERLINE,
          "style_attrs");
    CHECK(tui_style_eq(a, a), "style_eq equal");
    CHECK(!tui_style_eq(a, b), "style_eq different");
    CHECK(tui_style_eq(TUI_STYLE_DEFAULT, tui_style_make(TUI_COLOR_DEFAULT, TUI_COLOR_DEFAULT, 0)),
          "the default style");
    CHECK_INT(TUI_COLOR_256(200) & 0xFF, 200, "256-colour value");
    CHECK_INT(TUI_COLOR_RGB(1, 2, 3) & 0xFFFFFF, 0x010203, "rgb value");

    tui_screen *s = tui_screen_new(2, 20);
    tui_canvas c = tui_canvas_of(s);
    tui_canvas_put(c, 0, 0, "rgb", tui_style_make(TUI_COLOR_RGB(10, 20, 30), TUI_COLOR_256(99),
                                                  TUI_ATTR_ITALIC | TUI_ATTR_UNDERLINE | TUI_ATTR_DIM));
    char *raw = NULL;
    char *txt = cap_screen_text(s, &raw);
    CHECK_HAS(raw, "38;2;10;20;30", "RGB foreground");
    CHECK_HAS(raw, "48;5;99", "256-colour background");
    CHECK_HAS(raw, "2;3;4", "dim, italic and underline");
    free(txt); free(raw);
    tui_screen_free(s);
}

static void cap_canvas(void) {
    tui_screen *s = tui_screen_new(8, 30);
    tui_canvas whole = tui_canvas_of(s);
    CHECK_INT(tui_canvas_rows(whole), 8, "canvas rows");
    CHECK_INT(tui_canvas_cols(whole), 30, "canvas cols");
    tui_rect cr = tui_canvas_rect(whole);
    CHECK(cr.row == 0 && cr.col == 0 && cr.rows == 8 && cr.cols == 30, "canvas_rect");
    tui_canvas_clear(whole, TUI_STYLE_DEFAULT);

    tui_canvas sub = tui_canvas_sub(whole, tui_rect_make(2, 5, 3, 10));
    CHECK_INT(tui_canvas_rows(sub), 3, "sub rows");
    CHECK_INT(tui_canvas_cols(sub), 10, "sub cols");
    CHECK_INT(tui_canvas_put(sub, 0, 0, "abcdefghijklmnop", TUI_STYLE_DEFAULT), 10,
              "put is clipped to the canvas");
    CHECK_INT(tui_canvas_put(sub, 1, -2, "abcdef", TUI_STYLE_DEFAULT), 4,
              "negative column scrolls");
    tui_canvas_fill(sub, tui_rect_make(2, 0, 1, 4), TUI_STYLE_SELECTION);

    CHECK_INT(tui_canvas_put_aligned(whole, 5, "mid", TUI_ALIGN_CENTER, TUI_STYLE_DEFAULT), 13,
              "centre starts at");
    CHECK_INT(tui_canvas_put_aligned(whole, 6, "end", TUI_ALIGN_RIGHT, TUI_STYLE_DEFAULT), 27,
              "right starts at");
    CHECK_INT(tui_canvas_put_aligned(whole, 7, "beg", TUI_ALIGN_LEFT, TUI_STYLE_DEFAULT), 0,
              "left starts at");

    tui_canvas_hline(whole, 0, 0, 5, TUI_STYLE_DEFAULT);
    tui_canvas_vline(whole, 1, 29, 3, TUI_STYLE_DEFAULT);
    tui_canvas_box(whole, tui_rect_make(3, 20, 4, 8), "T", TUI_STYLE_ACCENT);
    tui_canvas_set_cursor(sub, 1, 2, 1);

    char *raw = NULL;
    char *text = cap_screen_text(s, &raw);
    CHECK_HAS(text, "abcdefghij", "put text");
    CHECK(strstr(text, "abcdefghijk") == NULL, "nothing outside the canvas");
    CHECK_HAS(text, "cdef", "scrolled text starts at its third character");
    CHECK_HAS(text, "mid", "centred");
    CHECK_HAS(text, "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80", "hline is U+2500");
    CHECK_HAS(text, "\xe2\x94\x82", "vline is U+2502");
    CHECK_HAS(text, "\xe2\x94\x8c", "box corner");
    CHECK_HAS(text, "T", "box title");
    CHECK_HAS(raw, "\x1b[0;1;7m", "reverse bold selection fill");
    CHECK_HAS(raw, "\x1b[?25h", "canvas cursor shown");
    free(text);
    free(raw);
    tui_screen_free(s);
}

static void cap_scheme(void) {
    CHECK_STR(tui_role_name(TUI_ROLE_TAB_ACTIVE), "tab.active", "role_name");
    CHECK_INT(tui_role_from_name("input.focus"), TUI_ROLE_INPUT_FOCUS, "role_from_name");
    CHECK_INT(tui_role_from_name("nope"), -1, "role_from_name of an unknown key");
    CHECK(tui_style_eq(tui_scheme_builtin(TUI_ROLE_ERROR), TUI_STYLE_ERROR), "builtin is the palette's");
    CHECK_INT(tui_role_from_name("warning"), TUI_ROLE_WARNING, "the warning role has a key");
    CHECK_INT(tui_scheme_builtin(TUI_ROLE_WARNING).fg, TUI_COLOR_256(208), "builtin warning is orange");

    tui_scheme sc;
    tui_scheme_defaults(&sc);
    CHECK(tui_style_eq(sc.styles[TUI_ROLE_HEADER], TUI_STYLE_HEADER), "defaults");
    tui_scheme_report rep;
    CHECK_INT(tui_scheme_parse(&sc, "error = green - underline,strike\nbogus = 1\n", "cap", &rep), 1,
              "parse reports a problem");
    CHECK_INT(rep.problems, 1, "report");
    CHECK_HAS(rep.first, "cap:2: unknown key", "report text");
    CHECK(tui_style_eq(sc.styles[TUI_ROLE_ERROR],
                       tui_style_make(TUI_GREEN, TUI_COLOR_DEFAULT, TUI_ATTR_UNDERLINE | TUI_ATTR_STRIKE)),
          "parsed style");

    /* a user scheme, selected by tuikit.conf, through the environment */
    char dir[256], path[300];
    snprintf(dir, sizeof dir, "%s/cap-scheme-%d", TUIKIT_TEST_TMPDIR, (int)getpid());
    CHECK(mkdir(dir, 0700) == 0 || errno == EEXIST, "fixture dir");
    snprintf(path, sizeof path, "%s/tuikit", dir);
    CHECK(mkdir(path, 0700) == 0 || errno == EEXIST, "fixture tuikit dir");
    snprintf(path, sizeof path, "%s/tuikit/schemes", dir);
    CHECK(mkdir(path, 0700) == 0 || errno == EEXIST, "fixture schemes dir");
    snprintf(path, sizeof path, "%s/tuikit/schemes/cap.scheme", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL, "scheme file written");
    if (f) { fputs("hint = blue - dim\n", f); fclose(f); }
    snprintf(path, sizeof path, "%s/tuikit/tuikit.conf", dir);
    f = fopen(path, "w");
    CHECK(f != NULL, "conf written");
    if (f) { fputs("scheme = cap\n", f); fclose(f); }
    setenv("XDG_CONFIG_HOME", dir, 1);
    CHECK_INT(tui_scheme_load(&sc, "cap", &rep), 0, "load by name");
    CHECK_INT(sc.styles[TUI_ROLE_HINT].fg, TUI_BLUE, "loaded");
    CHECK_INT(tui_scheme_init(), 0, "init selects by tuikit.conf");
    CHECK(tui_style_eq(tui_scheme_style(TUI_ROLE_HINT), tui_style_make(TUI_BLUE, TUI_COLOR_DEFAULT, TUI_ATTR_DIM)),
          "the active style");
    CHECK(tui_scheme_diagnostic() == NULL, "no diagnostic");
    CHECK_INT(tui_scheme_load(&sc, "no-such-scheme", &rep), 1, "a missing scheme is one problem");
    unlink(path);
    snprintf(path, sizeof path, "%s/tuikit/schemes/cap.scheme", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/tuikit/schemes", dir);
    rmdir(path);
    snprintf(path, sizeof path, "%s/tuikit", dir);
    rmdir(path);
    rmdir(dir);
    unsetenv("XDG_CONFIG_HOME");
    CHECK_INT(tui_scheme_init() >= 0, 1, "init again");
    (void)tui_scheme_diagnostic();

    CHECK(tui_style_eq(tui_selection_style(), tui_style_attrs(TUI_ATTR_BOLD | TUI_ATTR_REVERSE)),
          "the built-in selection is bold reverse as a value");
    CHECK_INT(tui_color_reduce(TUI_COLOR_RGB(0, 0, 0x5f), 256), TUI_COLOR_256(17), "reduce to 256");
    CHECK_INT(tui_color_reduce(TUI_COLOR_RGB(0, 0, 0x5f), 8), TUI_BLUE, "reduce to 8");
}

/* A variable of the environment set to @p value, or unset for NULL. */
static void put_env(const char *name, const char *value) {
    int rc = value ? setenv(name, value, 1) : unsetenv(name);
    CHECK_INT(rc, 0, name);
}

/* The colour depth and NO_COLOR: a new screen takes them from the
 * environment, the program sets them, and the widgets draw by them. */
static void cap_screen_colors(void) {
    static const struct { const char *term, *colorterm; int want; } env[] = {
        { "xterm-256color", NULL, 256 }, { "xterm", "truecolor", 256 },
        { "xterm", NULL, 16 },           { "linux", NULL, 8 },
        { NULL, NULL, 8 },
    };
    for (size_t i = 0; i < sizeof env / sizeof env[0]; i++) {
        put_env("TERM", env[i].term);
        put_env("COLORTERM", env[i].colorterm);
        tui_screen *s = tui_screen_new(2, 10);
        CHECK_INT(tui_screen_colors(s), env[i].want, env[i].term ? env[i].term : "no TERM");
        tui_screen_free(s);
    }
    put_env("NO_COLOR", "1");
    tui_screen *s = tui_screen_new(2, 10);
    CHECK_INT(tui_screen_no_color(s), 1, "NO_COLOR set: a new screen has it");
    tui_screen_free(s);
    put_env("NO_COLOR", "");
    s = tui_screen_new(2, 10);
    CHECK_INT(tui_screen_no_color(s), 0, "an empty NO_COLOR is no NO_COLOR");
    tui_screen_free(s);
    put_env("NO_COLOR", NULL);
    s = tui_screen_new(2, 10);
    CHECK_INT(tui_screen_no_color(s), 0, "no NO_COLOR");
    tui_screen_set_no_color(s, 5);
    CHECK_INT(tui_screen_no_color(s), 1, "set");
    tui_screen_set_colors(s, 100);
    CHECK_INT(tui_screen_colors(s), 16, "100 colours: 16");
    tui_screen_set_colors(s, 4096);
    CHECK_INT(tui_screen_colors(s), 256, "more than 256: 256");
    tui_screen_set_colors(s, 256);
    tui_screen_set_colors(NULL, 256);
    tui_screen_set_no_color(NULL, 1);
    CHECK_INT(tui_screen_colors(NULL), 8, "NULL: 8");
    CHECK_INT(tui_screen_no_color(NULL), 0, "NULL: no NO_COLOR");

    /* A menu draws its selection for the screen's depth: dark blue at 256. */
    tui_dialog d;
    static const char *const items[] = { "One", "Two" };
    CHECK_INT(tui_dialog_menu(&d, "Menu", items, 2, 0), 0, "menu");
    tui_buf b;
    tui_buf_init(&b);
    tui_screen_resize(s, 8, 30);
    tui_dialog_render(&d, tui_canvas_of(s));
    tui_screen_render(s, &b);
    CHECK_HAS(b.data, "48;5;17", "256 colours: the selection's background 17");
    tui_screen_set_colors(s, 8);
    tui_screen_invalidate(s);
    tui_canvas_clear(tui_canvas_of(s), TUI_STYLE_DEFAULT);
    tui_dialog_render(&d, tui_canvas_of(s));
    tui_buf_reset(&b);
    tui_screen_render(s, &b);
    CHECK(strstr(b.data, "48;5;17") == NULL, "8 colours: no background");
    tui_buf_free(&b);
    tui_dialog_free(&d);
    tui_screen_free(s);
}

int main(void) {
    CAP_RUN(cap_scheme);
    CAP_RUN(cap_screen);
    CAP_RUN(cap_screen_colors);
    CAP_RUN(cap_rect);
    CAP_RUN(cap_style);
    CAP_RUN(cap_canvas);
    return cap_finish("cap-draw");
}
