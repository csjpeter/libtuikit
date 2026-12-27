/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the registry of the pages and the helpers they share. */

#include "gallery.h"

#include <stdarg.h>
#include <stdio.h>

static const gal_page *const g_pages[] = {
    &gal_page_listview,  &gal_page_table,      &gal_page_tree,       &gal_page_histview,
    &gal_page_textview,  &gal_page_sgrview,    &gal_page_mdview,     &gal_page_htmlrender,
    &gal_page_lineedit,  &gal_page_textedit,   &gal_page_cmdline,    &gal_page_fieldset,
    &gal_page_settingdialog,
    &gal_page_dialog,    &gal_page_yesno,      &gal_page_filechooser,
    &gal_page_menu,      &gal_page_actions,    &gal_page_tabrow,     &gal_page_header,
    &gal_page_statusline, &gal_page_scheme,
};

int gal_page_count(void) { return (int)(sizeof g_pages / sizeof g_pages[0]); }

const gal_page *gal_page_at(int i) { return g_pages[i]; }

tui_style gal_plain(void) { return TUI_STYLE_DEFAULT; }

void gal_line(tui_canvas c, int row, const char *text, tui_style st) {
    tui_canvas_put(c, row, 0, text, st);
}

void gal_linef(tui_canvas c, int row, tui_style st, const char *fmt, ...) {
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    tui_canvas_put(c, row, 0, text, st);
}

int gal_is_char(const tui_event *ev, unsigned cp) { return TUI_EV_IS_CHAR(ev, cp); }

int gal_is_key(const tui_event *ev, tui_key key) {
    return ev->type == TUI_EV_KEY && ev->key == key && ev->mods == 0;
}

static void tree_item(void *ctx, tui_canvas row, int item, int selected) {
    const tui_tree *t = ctx;
    int r = tui_tree_row_at(t, item);
    tui_style st = tui_tree_row_style(t, r, selected ? TUI_STYLE_SELECTION : gal_plain());
    char text[160];
    tui_canvas_clear(row, st);
    int used = tui_tree_text(t, r, t->rows[r].id, text, sizeof text);
    tui_canvas_put(row, 0, 0, text, st);
    if (t->counts && t->rows[r].children > 0 && !tui_tree_is_open(t, r))
        gal_linef(tui_canvas_sub(row, tui_rect_make(0, used, 1, tui_canvas_cols(row) - used)), 0, st,
                  " (%d)", t->rows[r].children);
}

void gal_tree_render(tui_tree *t, tui_canvas c) {
    tui_listview_render(&t->list, c, gal_plain(), tree_item, t);
}
