/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* PTY suite of the Markdown document box: a file, search, contents, a link and back, through a terminal. */

#include "test_helpers.h"

int g_tests_run = 0;
int g_tests_failed = 0;

#ifndef MDDOC_FIXTURE
#error MDDOC_FIXTURE must be defined by the build
#endif
#ifndef MDDOC_DATA
#error MDDOC_DATA must be defined by the build
#endif

static PtySession *start(const char *mode) {
    PtySession *s = pty_open(80, 24);
    if (!s) return NULL;
    const char *argv[] = { MDDOC_FIXTURE, MDDOC_DATA "/guide.md", mode, NULL };
    if (pty_run(s, argv) != 0) {
        pty_close(s);
        return NULL;
    }
    return s;
}

/* Row @p row without its trailing blanks and the scroll bar of the last column. */
static const char *row_text(PtySession *s, int row) {
    static char buf[1024];
    pty_row_text(s, row, buf, sizeof buf);
    size_t n = strlen(buf);
    if (n >= 3 && (!strcmp(buf + n - 3, "\xE2\x96\x88") || !strcmp(buf + n - 3, "\xE2\x94\x82")))
        buf[n -= 3] = '\0';
    while (n && buf[n - 1] == ' ') buf[--n] = '\0';
    return buf;
}

static void test_shows_the_file(void) {
    PtySession *s = start(NULL);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "/ search", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "Guide");
    ASSERT_EQ_INT(pty_cell_bg(s, 0, 0), PTY_BG_BLUE, "the title bar");
    ASSERT_EQ_STR(row_text(s, 1), "Guide", "the first heading");
    ASSERT_EQ_INT(pty_cell_fg(s, 1, 0), PTY_FG_CYAN, "in the accent colour");
    ASSERT_SCREEN_CONTAINS(s, "\xE2\x80\xA2 the first point");
    ASSERT_SCREEN_CONTAINS(s, "\xE2\x94\x82 contents");
    ASSERT_SCREEN_CONTAINS(s, "o contents");
    ASSERT_SCREEN_CONTAINS(s, "? help");
    pty_send_key(s, PTY_KEY_PGDN);
    ASSERT_WAIT_FOR(s, "int main(void) {", TEST_NO_LIMIT);
    pty_send_str(s, "G");
    ASSERT_WAIT_FOR(s, "The last line of the appendix.", TEST_NO_LIMIT);
    pty_send_str(s, "g");
    ASSERT_WAIT_FOR(s, "the first point", TEST_NO_LIMIT);
    pty_send_str(s, "q");
    ASSERT_EQ_INT(pty_wait_exit(s, TEST_NO_LIMIT), 0, "q on the first file closes the box");
    pty_close(s);
}

static void test_search_and_contents(void) {
    PtySession *s = start(NULL);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "/ search", TEST_NO_LIMIT);
    pty_send_str(s, "/zephyr");
    ASSERT_WAIT_FOR(s, "/zephyr", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ENTER);
    ASSERT_WAIT_FOR(s, "The zephyr word is here, near the end.", TEST_NO_LIMIT);
    ASSERT_EQ_STR(row_text(s, 1), "The zephyr word is here, near the end.", "the match on top");
    pty_send_str(s, "/nowhere");
    pty_send_key(s, PTY_KEY_ENTER);
    ASSERT_WAIT_FOR(s, "Not found: nowhere", TEST_NO_LIMIT);
    pty_send_str(s, "g");
    ASSERT_WAIT_GONE(s, "Not found");
    pty_send_str(s, "o");
    ASSERT_WAIT_FOR(s, "Contents", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "    Deep");
    pty_send_str(s, "jjj");                     /* Guide, Lists, Table, Code */
    pty_send_key(s, PTY_KEY_ENTER);
    ASSERT_WAIT_GONE(s, "Contents");
    ASSERT_EQ_STR(row_text(s, 1), "Code", "the section on top");
    pty_send_key(s, PTY_KEY_CTRL_C);
    ASSERT_EQ_INT(pty_wait_exit(s, TEST_NO_LIMIT), 3, "ctrl-c quits");
    pty_close(s);
}

static void test_link_and_back(void) {
    PtySession *s = start(NULL);
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "/ search", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_TAB);
    ASSERT_WAIT_FOR(s, "Read the other file (other.md)", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ENTER);
    ASSERT_WAIT_FOR(s, "Guide \xC2\xB7 other.md", TEST_NO_LIMIT);
    ASSERT_EQ_STR(row_text(s, 1), "Other", "the other file");
    pty_send_key(s, PTY_KEY_BACK);
    ASSERT_WAIT_GONE(s, "other.md \xC2\xB7");
    ASSERT_WAIT_FOR(s, "Read the other file", TEST_NO_LIMIT);
    ASSERT_SCREEN_NOT_CONTAINS(s, "Guide \xC2\xB7 other.md");
    pty_send_key(s, PTY_KEY_TAB);
    pty_send_key(s, PTY_KEY_TAB);
    pty_send_key(s, PTY_KEY_ENTER);
    ASSERT_WAIT_FOR(s, "The details of the other file.", TEST_NO_LIMIT);
    ASSERT_EQ_STR(row_text(s, 1), "Details", "the #details section");
    pty_send_key(s, PTY_KEY_LEFT);
    ASSERT_WAIT_GONE(s, "The details of the other file.");
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_EQ_INT(pty_wait_exit(s, TEST_NO_LIMIT), 0, "Esc on the first file closes");
    pty_close(s);
}

static void test_help_and_dialog(void) {
    PtySession *s = start("dialog");
    ASSERT(s != NULL, "start");
    ASSERT_WAIT_FOR(s, "/ search", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "The program under the box");
    ASSERT_CELL_TEXT(s, 1, 1, "\xE2\x94\x8C");
    ASSERT_SCREEN_CONTAINS(s, " Guide ");
    pty_send_str(s, "?");
    ASSERT_WAIT_FOR(s, "Document help", TEST_NO_LIMIT);
    ASSERT_SCREEN_CONTAINS(s, "the contents: jump to a section");
    pty_send_str(s, "d");
    ASSERT_WAIT_FOR(s, "Document view", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_WAIT_GONE(s, "Document view");
    ASSERT_SCREEN_NOT_CONTAINS(s, "Document help");
    pty_send_str(s, "n");
    ASSERT_WAIT_FOR(s, "No search: / starts one", TEST_NO_LIMIT);
    pty_send_key(s, PTY_KEY_ESC);
    ASSERT_EQ_INT(pty_wait_exit(s, TEST_NO_LIMIT), 0, "Esc closes");
    pty_close(s);
}

static const TestCase tests[] = {
    TEST_CASE(test_shows_the_file),
    TEST_CASE(test_search_and_contents),
    TEST_CASE(test_link_and_back),
    TEST_CASE(test_help_and_dialog),
};

int main(int argc, char **argv) {
    return RUN_SUITE("mddoc", tests, 40);
}
