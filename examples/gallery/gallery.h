/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the page interface shared by the gallery and its pages. */

#ifndef TUIKIT_GALLERY_H
#define TUIKIT_GALLERY_H

#include <tuikit/tuikit.h>

#include <stddef.h>

#define GAL_MAX_OPTS 6

/* What a page's key function says about an event. */
enum {
    GK_PASS = 0,  /* not used: the gallery may use it (Esc goes back to the tree) */
    GK_USED = 1,  /* used by the widget */
    GK_LEAVE = 2  /* the widget is finished: back to the tree */
};

/* A feature with settings: the number key of its place in the page's list
 * cycles through the values while the tree has the focus. */
typedef struct gal_option {
    const char        *name;     /* "colors" */
    const char        *func;     /* the library function the option reaches */
    const char *const *values;
    int                nvalues;
} gal_option;

/* One page: a widget header of the library shown live. */
typedef struct gal_page {
    const char                *header;   /* the public header, without ".h" */
    const char                *group;    /* the group of the tree */
    const char                *title;    /* the row of the tree */
    const char                *func;     /* the function named on the status line at first */
    const char                *intro;    /* one line under the title */
    const gal_option          *opts;
    int                        nopts;
    const tui_statusline_hint *hints;    /* the keys of the live widget */
    int                        nhints;
    size_t                     state_size;
    /* Build (or rebuild) the widget from the option values. */
    void (*setup)(void *state, const int *values);
    void (*teardown)(void *state);
    int  (*key)(void *state, const tui_event *ev);
    void (*draw)(void *state, tui_canvas c);
    /* A descriptor to watch (file chooser), or -1; ready() runs when it is readable. */
    int  (*watch_fd)(const void *state);
    void (*ready)(void *state);
} gal_page;

/* The registry (pages.c). */
int               gal_page_count(void);
const gal_page   *gal_page_at(int i);

/* Helpers for the pages (pages.c). */
void gal_line(tui_canvas c, int row, const char *text, tui_style st);
void gal_linef(tui_canvas c, int row, tui_style st, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
int  gal_is_char(const tui_event *ev, unsigned cp);
int  gal_is_key(const tui_event *ev, tui_key key);
tui_style gal_plain(void);
/* Draws a tui_tree whose row ids are its labels: the marker, the indent, the colours of
 * a branch and of the selection and the child count, with tui_tree_text() and
 * tui_tree_row_style().  tui_tree_render() needs a callback of five parameters, one more
 * than the code measures of this project allow. */
void gal_tree_render(tui_tree *t, tui_canvas c);

/* The pages themselves. */
extern const gal_page gal_page_listview, gal_page_table, gal_page_tree, gal_page_histview;
extern const gal_page gal_page_textview, gal_page_sgrview, gal_page_mdview, gal_page_htmlrender;
extern const gal_page gal_page_lineedit, gal_page_textedit, gal_page_cmdline;
extern const gal_page gal_page_fieldset, gal_page_settingdialog;
extern const gal_page gal_page_dialog, gal_page_yesno, gal_page_filechooser, gal_page_actions;
extern const gal_page gal_page_menu, gal_page_tabrow, gal_page_header, gal_page_statusline;
extern const gal_page gal_page_scheme;

#endif /* TUIKIT_GALLERY_H */
