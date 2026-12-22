/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-23 */
/* Unit tests of tui_table scrolling: section rows stay above the first row of their block. */

#include "test_helpers.h"
#include "tuikit/table.h"

#include <string.h>

int g_tests_run = 0;
int g_tests_failed = 0;

/* Row 0 is a section row, rows 1..6 are data rows. */
static void model_row(void *ctx, int index, tui_table_row *r) {
    (void)ctx;
    if (index == 0) {
        tui_table_row_kind(r, TUI_ROW_SECTION);
        tui_table_row_text(r, "head");
    }
}

static void model_cell(void *ctx, int index, int col, tui_table_cell *c) {
    (void)ctx; (void)index; (void)col;
    tui_table_cell_put(c, "x", TUI_STYLE_DEFAULT);
}

static const tui_table_col g_cols[] = {
    { "C", 4, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
};

static void key(tui_event *ev, tui_key k) {
    memset(ev, 0, sizeof(*ev));
    ev->type = TUI_EV_KEY;
    ev->key = k;
}

static void test_table_heading_stays_above_first_row(void) {
    tui_table_model m = { model_row, model_cell, NULL };
    tui_table t;
    tui_table_init(&t, g_cols, 1, &m);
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
    tui_table_free(&t);
}

static const TestCase tests[] = {
    TEST_CASE(test_table_heading_stays_above_first_row),
};

int main(int argc, char **argv) {
    return RUN_SUITE("table-scroll", tests, 5);
}
