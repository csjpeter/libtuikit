/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-21 */
/* PTY suite of the help page and the view description. */

#include "test_helpers.h"

int g_tests_run = 0;
int g_tests_failed = 0;

#ifndef VIEWDOC_FIXTURE
#error VIEWDOC_FIXTURE must be defined by the build
#endif

static PtySession *start_at(const char *arg, int cols, int rows) {
    PtySession *s = pty_open(cols, rows);
    if (!s) return NULL;
    const char *argv[] = { VIEWDOC_FIXTURE, arg, NULL };
    if (pty_run(s, argv) != 0) {
        pty_close(s);
        return NULL;
    }
    return s;
}

static PtySession *start(const char *arg) { return start_at(arg, 80, 24); }

/* The description, opened by ? and d. */
static void open_desc(PtySession *s) {
    ASSERT_WAIT_FOR(s, "check: ok", TEST_NO_LIMIT);
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Work help", TEST_NO_LIMIT);
    pty_send_str(s, "d");
    ASSERT_WAIT_FOR(s, "Work view", TEST_NO_LIMIT);
}

/* Row @p row holds @p text after the frame. */
static int framed(PtySession *s, int row, const char *text) {
    char want[200];
    snprintf(want, sizeof want, "\xE2\x94\x82%s", text);
    return pty_row_contains(s, row, want);
}

static void test_page_and_description(void) {
    PtySession *s = start(NULL);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "check: ok", TEST_NO_LIMIT);
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Work help", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "Press d: what this view is and what each column means.");
    ASSERT_SCREEN_CONTAINS(s, "This view");
    ASSERT_SCREEN_CONTAINS(s, "open the row");
    ASSERT_SCREEN_CONTAINS(s, "Every view");
    ASSERT_SCREEN_CONTAINS(s, "this page");
    ASSERT_SCREEN_NOT_CONTAINS(s, "what it is doing now");
    pty_send_str(s, "d");
    ASSERT_WAIT_FOR(s, "Work view", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "The tickets in work and what works on them.");
    ASSERT_SCREEN_CONTAINS(s, "ITEM          Item");
    ASSERT_SCREEN_CONTAINS(s, "              the ticket or its session");
    ASSERT_SCREEN_CONTAINS(s, "NOTE          Note");
    ASSERT_SCREEN_NOT_CONTAINS(s, "Press d");
    pty_send_key(s, PTY_KEY_ESC);                    /* closes the description and the page */
    ASSERT_WAIT_GONE(s, "Work view");
    ASSERT_SCREEN_NOT_CONTAINS(s, "Work help");
    pty_send_str(s, "q");
    pty_close(s);
}

/* 120 columns: the wide form, the hanging indent at the definition column. */
static void test_wide(void) {
    PtySession *s = start_at(NULL, 120, 30);
    ASSERT(s != NULL, "start");
    open_desc(s);
    ASSERT(framed(s, 7, "STATE         State"), "the term in bold beside its expansion");
    ASSERT(framed(s, 8, "              What it is doing now."), "the summary sentence alone");
    ASSERT(framed(s, 9, "              run  an agent works on it"), "the legend, aligned");
    ASSERT(framed(s, 10, "              N    needs your answer"), "its second mark");
    ASSERT(framed(s, 11, "              The state is read from the tracker every few seconds, so it can lag behind the"),
           "the detail at the definition column");
    ASSERT(framed(s, 12, "              ticket that waits for a gate place shows no mark."),
           "a wrapped line under it, not under the term");
    ASSERT(framed(s, 13, "              policies/tui-interface-model.md"), "the reference last");
    ASSERT_CELL_ATTR(s, 7, 2, PTY_ATTR_BOLD);                        /* the term */
    ASSERT_CELL_ATTR(s, 7, 16, PTY_ATTR_BOLD);                       /* the letters it is made of */
    ASSERT_EQ_INT(pty_cell_fg(s, 9, 16), PTY_FG_GREEN, "run in its colour");
    ASSERT_EQ_INT(pty_cell_fg(s, 10, 16), PTY_FG_RED, "N in its colour");
    ASSERT_EQ_INT(pty_cell_fg(s, 9, 21), PTY_FG_DEFAULT, "the meaning in the text's");
    ASSERT_CELL_ATTR(s, 13, 16, PTY_ATTR_DIM);                       /* the reference */
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_WAIT_GONE(s, "Work view");
    pty_send_str(s, "q");
    pty_close(s);
}

/* 60 columns: the narrow form, the term alone, the definition indented by 4. */
static void test_narrow(void) {
    PtySession *s = start_at(NULL, 60, 30);
    ASSERT(s != NULL, "start");
    open_desc(s);
    ASSERT(framed(s, 8, "STATE  "), "the term alone on its line");
    ASSERT(framed(s, 9, "    State"), "the expansion indented by 4");
    ASSERT(framed(s, 10, "    What it is doing now."), "the summary");
    ASSERT(framed(s, 11, "    run  an agent works on it"), "the legend");
    ASSERT(framed(s, 12, "    N    needs your answer"), "aligned");
    ASSERT(framed(s, 13, "    The state is read from the tracker every few"), "the detail");
    ASSERT(framed(s, 14, "    seconds, so it can lag behind the screen of the"), "every line indented");
    ASSERT(framed(s, 16, "    mark."), "to the last");
    ASSERT(framed(s, 17, "    policies/tui-interface-model.md"), "the reference");
    ASSERT_CELL_ATTR(s, 8, 2, PTY_ATTR_BOLD);
    ASSERT_EQ_INT(pty_cell_fg(s, 11, 6), PTY_FG_GREEN, "run in its colour");
    ASSERT_CELL_ATTR(s, 17, 6, PTY_ATTR_DIM);
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_WAIT_GONE(s, "Work view");
    pty_send_str(s, "q");
    pty_close(s);
}

static void test_search_keeps_d(void) {
    PtySession *s = start(NULL);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "check: ok", TEST_NO_LIMIT);
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Work help", TEST_NO_LIMIT);
    pty_send_str(s, "/d");                           /* a d typed in the search is text */
    ASSERT_WAIT_FOR(s, "describe the row", TEST_NO_LIMIT);
    ASSERT_SCREEN_NOT_CONTAINS(s, "Work view");
    pty_close(s);
}

static void test_a_column_not_described(void) {
    PtySession *s = start("bad");
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "check: column \"NOTE\" is not described", TEST_NO_LIMIT);
    pty_close(s);
}

static const TestCase tests[] = {
    TEST_CASE(test_page_and_description),
    TEST_CASE(test_wide),
    TEST_CASE(test_narrow),
    TEST_CASE(test_search_keeps_d),
    TEST_CASE(test_a_column_not_described),
};

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    return RUN_SUITE("viewdoc", tests, 30);
}
