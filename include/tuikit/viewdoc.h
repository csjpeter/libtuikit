/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-21 */
/* Public API: tui_viewdoc, the help page and the view description. */

#ifndef LIBTUIKIT_VIEWDOC_H
#define LIBTUIKIT_VIEWDOC_H

/**
 * @file tuikit/viewdoc.h
 * @brief The help page (?) and the view description (d), one rule for every program.
 *
 * A view registers once: its keys, a statement of what it is for and one
 * line for each column of its table (tui_viewdoc).  The page the key ?
 * opens lists the keys of the view, then the keys of every view, and its
 * first line reminds of d; d opens the description in a dialog of its own
 * (the statement, then a line for each column); Esc closes the description
 * and the page with it.  A helper compares the columns of a table with the
 * registered ones, for the tests of the programs.  See tui_viewdoc_open(3);
 * policies/tui-interface-model.md, "The help page and the view description".
 *
 * Since TUI-169 that dialog is a document box (tui_mddoc) and each column a
 * definition with a hanging indent.  The optional parts of a column
 * (tui_viewdoc_more: the expansion of a short title, a legend of its marks,
 * a detail, a reference) are given with tui_viewdoc_set_more(); further
 * helpers find a short form without its expansion.
 */

#include "tuikit/api.h"
#include "tuikit/canvas.h"
#include "tuikit/dialog.h"
#include "tuikit/event.h"
#include "tuikit/table.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief One column of a view's table and what it holds. */
typedef struct tui_viewdoc_col {
    const char *title;   /**< the header text of the column, as the table shows it */
    const char *text;    /**< one line: what the column holds */
} tui_viewdoc_col;

/** @brief A mark a column shows (a glyph, a letter, a short word) and what it
 *         means: one line of the column's legend (TUI-169). */
typedef struct tui_viewdoc_mark {
    const char *mark;      /**< as the cell shows it: "✓", "N", "wait" */
    const char *meaning;   /**< what it says */
    int         role;      /**< its colour, a tui_role (0, TUI_ROLE_TEXT: the text's) */
} tui_viewdoc_mark;

/**
 * @brief The optional parts of the description of one column (TUI-169).
 *        An array of them runs beside tui_viewdoc.cols, one for each
 *        column; a NULL field (or a zero count) leaves its part out.
 *        Nothing is copied.
 */
typedef struct tui_viewdoc_more {
    const char             *expands;  /**< the full words of a short title ("Code and Test
                                           Review" for CTR), its letters marked; for a short
                                           name that is no abbreviation, what it means */
    const tui_viewdoc_mark *marks;    /**< the legend: the marks the column shows */
    int                     nmarks;
    const char             *detail;   /**< a paragraph after the legend */
    const char             *ref;      /**< the policy or manual it comes from: dim, last */
    const char             *kind;     /**< the name the column is shown under when its
                                           title is empty (a job the user added) */
} tui_viewdoc_more;

/** @brief What a program registers for a view.  Nothing is copied. */
typedef struct tui_viewdoc {
    const char *name;                /**< "Work": the dialog is titled "Work view" */
    const char *statement;           /**< what the view is for (a view that is no
                                          table says what it shows and what each part means) */
    const tui_viewdoc_col *cols;     /**< one entry for each column of the table; NULL for none */
    int ncols;
    const char *const *keys;         /**< the keys of this view: key, description, key, ... */
    int nkeys;                       /**< pairs */
} tui_viewdoc;

/** @brief An open help page.  Read @c state; the rest is private to the widget. */
typedef struct tui_viewdoc_page {
    tui_dialog_state    state;       /**< OPEN while the page or the description is up */
    const tui_viewdoc  *view;
    tui_dialog          help;        /* the page */
    tui_dialog          desc;        /* the description, when @c in_desc */
                                     /* unused since TUI-169: the description is a
                                        document box (kept for the size) */
    int                 in_desc;
    const char        **pairs;       /* the rows of the page (own array, strings not copied) */
    void               *reserved[2];
                                     /* reserved: the optional parts of the columns,
                                        the open description (TUI-169) */
} tui_viewdoc_page;

/**
 * @brief Opens the help page of @p view: first a line that reminds of d, then
 *        the keys of the view, then the @p ncommon keys of every view
 *        (@p common holds key and description in pairs; NULL for none).
 * @return 0, or -1 with errno (EINVAL, ENOMEM).
 */
TUI_API int tui_viewdoc_open(tui_viewdoc_page *p, const tui_viewdoc *view,
                             const char *const *common, int ncommon);

/**
 * @brief Gives the page opened by tui_viewdoc_open() the optional parts of
 *        each column's description, before d is pressed: @p more holds one
 *        entry for each of the view's columns (NULL: none).  Nothing is
 *        copied: @p more lives as long as the page.  Safe with a NULL page.
 */
TUI_API void tui_viewdoc_set_more(tui_viewdoc_page *p, const tui_viewdoc_more *more);

/**
 * @brief Gives the page one event: d (outside the search of the page) opens the
 *        description, Esc, q or Backspace close the page, or the description
 *        and the page with it; the rest is the help dialog's (scroll, search).
 * @return The state afterwards: TUI_DIALOG_OPEN until it closed (TUI_DIALOG_OK).
 */
TUI_API tui_dialog_state tui_viewdoc_handle(tui_viewdoc_page *p, const tui_event *ev);

/** @brief Draws the page, or the description over it, centred in @p c. */
TUI_API void tui_viewdoc_render(tui_viewdoc_page *p, tui_canvas c);

/** @brief Frees the page.  Safe after a failed open. */
TUI_API void tui_viewdoc_free(tui_viewdoc_page *p);

/**
 * @brief The text of the description: the statement, a blank line, then one
 *        line "TITLE  text" for each column, the titles padded to the widest.
 * @return the length written (as snprintf), or -1 with errno (EINVAL).
 */
TUI_API int tui_viewdoc_text(const tui_viewdoc *view, char *out, size_t size);

/**
 * @brief The description as Markdown, as d shows it: the statement, then for
 *        each column a definition (tui_mdview_init(3), "Definition lists"):
 *        the title (an empty one: tui_viewdoc_more.kind) as the term, then
 *        the expansion with the letters of the title in bold, the first
 *        sentence of the text (the summary), the marks as legend entries
 *        ("`N` new"), the rest of the text and the detail as one paragraph,
 *        and the reference as a code span.  The texts are escaped: what a
 *        program registers is shown as it is written.
 * @param more NULL, or one entry for each column.
 * @return the length written (as snprintf), or -1 with errno (EINVAL, ENOMEM).
 */
TUI_API int tui_viewdoc_markdown(const tui_viewdoc *view, const tui_viewdoc_more *more,
                                 char *out, size_t size);

/**
 * @brief Compares the column titles of @p cols (a table's, @p ncols of them) with
 *        the registered columns of @p view, in order.  A column without a title
 *        (a mark column) is left out of the comparison.
 * @param msg  where to say the first difference (may be NULL)
 * @return 0 when they agree; -1 when a column is not described, or a description
 *         names a column that is gone.
 */
TUI_API int tui_viewdoc_check(const tui_viewdoc *view, const tui_table_col *cols, int ncols,
                              char *msg, size_t size);

/**
 * @brief Every abbreviation of @p view expanded: a registered title that is a
 *        short form (no small letter, no letter at all, or a word ending in
 *        '.') without tui_viewdoc_more.expands, and a mark without its
 *        meaning, are reported.
 * @param more NULL, or one entry for each column of @p view.
 * @return 0 when all holds; -1 with the first finding in @p msg (may be
 *         NULL); -1 with errno EINVAL for a bad view.
 */
TUI_API int tui_viewdoc_check_abbrev(const tui_viewdoc *view, const tui_viewdoc_more *more,
                                     char *msg, size_t size);

/**
 * @brief Checks a cell the view shows in a column whose optional parts are
 *        @p col (NULL: none): a word of @p cell that is a short form (no
 *        small letter and no digit, at most 4 cells wide, a lone symbol
 *        included: "N", "✓", "SEC") must be a mark of the column's legend;
 *        the whole cell may be a mark too.
 * @return 0 when it is explained; -1 with the finding in @p msg (may be
 *         NULL); -1 with errno EINVAL for a NULL cell.
 */
TUI_API int tui_viewdoc_check_cell(const tui_viewdoc_more *col, const char *cell, char *msg,
                                   size_t size);

#ifdef __cplusplus
}
#endif

#endif /* LIBTUIKIT_VIEWDOC_H */
