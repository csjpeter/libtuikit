/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* PTY suite of tuikit-gallery: every page opened, entered, used with one key, left. */

/*
 * TUI-185.  Every page of the gallery through a real terminal at 80x24:
 * the tree is walked to the page (the groups are closed on opening), the
 * page shows its title and header, Enter goes into the live widget, one of
 * the widget's own keys is used and its effect is read from the screen, and
 * Esc comes back to the tree.  Further tests: the layout and its colours,
 * the options switched live and named on the status line, the help, the
 * terminal too small, and the keys that quit.
 */

#include "test_helpers.h"

int g_tests_run = 0;
int g_tests_failed = 0;

#ifndef GALLERY
#error GALLERY must be defined by the build
#endif

static PtySession *start_gallery(int cols, int rows) {
    PtySession *s = pty_open(cols, rows);
    if (!s) return NULL;
    const char *argv[] = { GALLERY, NULL };
    if (pty_run(s, argv) != 0) {
        pty_close(s);
        return NULL;
    }
    return s;
}

/* Leaves by ctrl-c (the gallery quits at once, status 0) and waits for the exit: a program ended by
 * pty_close()'s SIGTERM writes no coverage counters, and the pages would count as never run. */
static void quit_gallery(PtySession *s) {
    pty_send_key(s, PTY_KEY_CTRL_C);
    ASSERT_EXIT_STATUS(s, 0, TEST_NO_LIMIT);
    pty_close(s);
}

/* One page: where it is in the tree, the key to use and what shows. */
typedef struct {
    int         group;      /* the group's place among the groups */
    int         index;      /* the page's place in its group */
    const char *header;     /* "(listview.h)" in the title of the box */
    int         esc_first;  /* the widget closes itself on Esc: send it before leaving */
    const char *keys;       /* raw bytes for the live widget */
    const char *expect;     /* a text the screen must show after the keys */
} page_spec;

static void go_to_page(PtySession *s, const page_spec *p) {
    for (int i = 0; i < p->group; i++) pty_send_str(s, "j");
    pty_send_str(s, "\r");
    for (int i = 0; i <= p->index; i++) pty_send_str(s, "j");
}

static void use_page(const page_spec *p) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    go_to_page(s, p);
    char title[64];
    snprintf(title, sizeof title, "(%s.h)", p->header);
    ASSERT_WAIT_FOR(s, title, TEST_NO_LIMIT);
    pty_send_str(s, "\r");                       /* into the live widget */
    ASSERT_WAIT_FOR(s, "Esc tree", TEST_NO_LIMIT);
    if (p->esc_first) pty_send_key(s, PTY_KEY_ESC);
    else pty_send_str(s, p->keys);
    ASSERT_WAIT_FOR(s, p->expect, TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ESC);                /* back to the tree */
    ASSERT_WAIT_FOR(s, "Enter widget", TEST_NO_LIMIT);
    quit_gallery(s);
}

#define PAGE_TEST(name, g, i, hdr, esc, keys, expect) \
    static void name(void) { \
        static const page_spec p = { g, i, hdr, esc, keys, expect }; \
        use_page(&p); \
    }

PAGE_TEST(test_page_listview, 0, 0, "listview", 0, "j", "selected 1 of 5")
PAGE_TEST(test_page_table, 0, 1, "table", 0, "j", "selected 2,")
PAGE_TEST(test_page_tree, 0, 2, "tree", 0, "o", "web service")
PAGE_TEST(test_page_histview, 0, 3, "histview", 0, "j", "> 2026-12-26 18:02")
PAGE_TEST(test_page_textview, 1, 0, "textview", 0, "a", "Appended line 1")
PAGE_TEST(test_page_sgrview, 1, 1, "sgrview", 0, "j", "top line 1 of")
PAGE_TEST(test_page_mdview, 1, 2, "mdview", 0, "e", "Filler line 5")
PAGE_TEST(test_page_htmlrender, 1, 3, "htmlrender", 0, "j", "top line 1 of")
PAGE_TEST(test_page_lineedit, 2, 0, "lineedit", 0, "abc\r", "accepted: \"abc\"")
PAGE_TEST(test_page_textedit, 2, 1, "textedit", 0, "hi", "line 1 col 3")
PAGE_TEST(test_page_cmdline, 2, 2, "cmdline", 0, ":echo hello\r", "hello")
PAGE_TEST(test_page_fieldset, 2, 3, "fieldset", 0, "bob", "bob")
PAGE_TEST(test_page_settingdialog, 2, 4, "settingdialog", 0, "\r", "OK: the value is \"30\"")
PAGE_TEST(test_page_dialog, 3, 0, "dialog", 0, "\r", "OK: answer=")
PAGE_TEST(test_page_yesno, 3, 1, "yesno", 0, "y", "result: YES")
PAGE_TEST(test_page_filechooser, 3, 2, "filechooser", 1, "", "cancelled")
PAGE_TEST(test_page_menu, 4, 0, "menu", 0, "2", "opened: Issues")
PAGE_TEST(test_page_actions, 4, 1, "actions", 0, "n", "chosen: New item")
PAGE_TEST(test_page_tabrow, 4, 2, "tabrow", 0, "2", "view of tab 2 of 3")
PAGE_TEST(test_page_header, 4, 3, "header", 0, "w", "notice: \"standing warning\"")
PAGE_TEST(test_page_statusline, 4, 4, "statusline", 0, "/x\r", "accepted: \"x\"")
PAGE_TEST(test_page_scheme, 4, 5, "scheme", 0, "j", "> header")


/* The palette's roles as libptytest reports them. */
static const PtyStyleKey g_legend[] = {
    { '.', PTY_ATTR_NONE, PTY_FG_DEFAULT, PTY_BG_DEFAULT },
    { 'H', PTY_ATTR_BOLD, PTY_FG_WHITE, PTY_BG_BLUE },       /* the header bar */
    { 'A', PTY_ATTR_BOLD, PTY_FG_CYAN, PTY_BG_DEFAULT },     /* accent: the frame of the focused part */
    { 'R', PTY_ATTR_REVERSE, PTY_FG_DEFAULT, PTY_BG_DEFAULT }, /* the status line */
    { 0, 0, 0, 0 } };

/* The first screen: header, both frames, the closed groups, the hints, the function in use. */
static void test_first_screen(void) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "+ Lists and tables (4)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "+ Text and documents (4)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "+ Editing and forms (5)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "+ Dialogs (3)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "+ Menus and bars (6)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "Enter widget  1-6 option  Esc quit  ? help", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "tui_tree_handle", TEST_NO_LIMIT);
    const char *const head[] = { "HHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHH", NULL };
    ASSERT_REGION_STYLE(s, PTY_REGION(0, 0, 1, 80), head, g_legend);
    const char *const status[] = { "R", NULL };
    ASSERT_REGION_STYLE(s, PTY_REGION(23, 0, 1, 1), status, g_legend);
    const char *const tree_frame[] = { "AAAA", NULL };   /* the tree has the focus: its frame is the accent */
    ASSERT_REGION_STYLE(s, PTY_REGION(1, 0, 1, 4), tree_frame, g_legend);
    pty_send_str(s, "\r");
    ASSERT_WAIT_FOR(s, "- Lists and tables", TEST_NO_LIMIT);
    quit_gallery(s);
}

/* The options are switched with the number keys while the tree has the focus,
 * and the status line names the function and the option in use. */
static void test_options_named(void) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    pty_send_str(s, "\rjj");                      /* the table page */
    ASSERT_WAIT_FOR(s, "(table.h)", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "1 columns=fixed, sorted", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "tui_table_render", TEST_NO_LIMIT);
    pty_send_str(s, "1");
    ASSERT_WAIT_FOR(s, "tui_table_col: columns = fit content", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "1 columns=fit content", TEST_NO_LIMIT);
    pty_send_str(s, "4");
    ASSERT_WAIT_FOR(s, "tui_table_set_colors: colors = 16", TEST_NO_LIMIT);
    pty_send_str(s, "6");
    ASSERT_WAIT_FOR(s, "tui_table_set_footer: footer = one footer row", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "Total", TEST_NO_LIMIT);
    quit_gallery(s);
}

/* ? lists the keys, in the tree and in a widget; q closes the list and does not quit. */
static void test_help(void) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Gallery keys", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "go into the live widget", TEST_NO_LIMIT);
    pty_send_str(s, "q");                         /* q closes it, like Esc, and cannot join a later key */
    pty_send_str(s, "\rj");
    ASSERT_WAIT_FOR(s, "(listview.h)", TEST_NO_LIMIT);
    pty_send_str(s, "\r");                       /* into the widget: ? is the gallery's there too */
    ASSERT_WAIT_FOR(s, "Esc tree", TEST_NO_LIMIT);
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Gallery keys", TEST_NO_LIMIT);
    quit_gallery(s);
}

/* The tree focus: Enter on a group opens and closes it; Right and Left do too. */
static void test_group_toggle(void) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    pty_send_str(s, "\r");
    ASSERT_WAIT_FOR(s, "    histview", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_LEFT);
    ASSERT_WAIT_FOR(s, "+ Lists and tables (4)", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_RIGHT);
    ASSERT_WAIT_FOR(s, "    histview", TEST_NO_LIMIT);
    quit_gallery(s);
}

/* Below 80x24 a notice replaces the layout; Esc quits. */
static void test_too_small(void) {
    PtySession *s = start_gallery(60, 20);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Terminal too small", TEST_NO_LIMIT);
    ASSERT_WAIT_FOR(s, "The terminal is 60x20; tuikit-gallery needs 80x24.", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_EXIT_STATUS(s, 0, TEST_NO_LIMIT);
    pty_close(s);
}

/* Esc at the tree quits; ctrl-c quits at once from inside a widget. */
static void test_quit_keys(void) {
    PtySession *s = start_gallery(80, 24);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_EXIT_STATUS(s, 0, TEST_NO_LIMIT);
    pty_close(s);
    s = start_gallery(80, 24);
    ASSERT(s != NULL, "start again");
    ASSERT_WAIT_FOR(s, "Widgets", TEST_NO_LIMIT);
    pty_send_str(s, "\rj\r");
    ASSERT_WAIT_FOR(s, "Esc tree", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_CTRL_C);
    ASSERT_EXIT_STATUS(s, 0, TEST_NO_LIMIT);
    pty_close(s);
}

static const TestCase tests[] = {
    TEST_CASE(test_first_screen), TEST_CASE(test_options_named), TEST_CASE(test_help),
    TEST_CASE(test_group_toggle), TEST_CASE(test_too_small), TEST_CASE(test_quit_keys),
    TEST_CASE(test_page_listview), TEST_CASE(test_page_table), TEST_CASE(test_page_tree),
    TEST_CASE(test_page_histview), TEST_CASE(test_page_textview), TEST_CASE(test_page_sgrview),
    TEST_CASE(test_page_mdview), TEST_CASE(test_page_htmlrender), TEST_CASE(test_page_lineedit),
    TEST_CASE(test_page_textedit), TEST_CASE(test_page_cmdline), TEST_CASE(test_page_fieldset),
    TEST_CASE(test_page_settingdialog), TEST_CASE(test_page_dialog), TEST_CASE(test_page_yesno),
    TEST_CASE(test_page_filechooser), TEST_CASE(test_page_menu), TEST_CASE(test_page_actions),
    TEST_CASE(test_page_tabrow), TEST_CASE(test_page_header), TEST_CASE(test_page_statusline),
    TEST_CASE(test_page_scheme),
};

int main(int argc, char **argv) {
    return RUN_SUITE("gallery-pty", tests, 30);
}
