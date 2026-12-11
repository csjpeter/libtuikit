/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* Public API: tui_mddoc, a ready Markdown document box: title, keys, search, contents, links. */

#ifndef LIBTUIKIT_MDDOC_H
#define LIBTUIKIT_MDDOC_H

/**
 * @file tuikit/mddoc.h
 * @brief A Markdown document in a box of its own, in a few calls (TUI-165).
 *
 * The box is built on tui_mdview: a title, the document, and a footer of
 * keys.  It scrolls by line, page, top and end; / searches (n and N move to
 * the next and the previous match, c clears it); o opens the contents (the
 * headings) to jump to a section; Tab and Shift-Tab select a link and Enter
 * follows it: a relative link to another local .md file opens that file
 * (with an optional #section), a link to #section jumps within the
 * document.  Left, Backspace, q and Esc go back to the file before, and
 * from the first one close the box; ? opens the help page of the box, and
 * d in it the description (tui_viewdoc).
 *
 * Like the other widgets it does not block and does not read the terminal:
 * the program gives it the events (tui_mddoc_handle()), draws it
 * (tui_mddoc_render()) and closes it once its state is no longer
 * TUI_DIALOG_OPEN.  The colours are the scheme's.  See tui_mddoc_open(3);
 * policies/tui-interface-model.md, "Elements" (the ready document box).
 */

#include "tuikit/api.h"
#include "tuikit/canvas.h"
#include "tuikit/dialog.h"
#include "tuikit/event.h"
#include "tuikit/mdview.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief A document box.  Read @c state; the rest is private. */
typedef struct tui_mddoc {
    tui_dialog_state state;   /**< OPEN; OK when it was closed (back from the first
                                   document); CANCELLED on ctrl-c: the program quits */
    void            *priv;    /* private */
    void            *reserved[2];
} tui_mddoc;

/**
 * @brief Opens a box with the Markdown @p md (copied) under @p title
 *        (copied; NULL is ""). A relative link in it is taken from the
 *        current directory.
 * @return 0, or -1 with errno (EINVAL, ENOMEM).
 */
TUI_API int tui_mddoc_open(tui_mddoc *d, const char *title, const char *md);

/**
 * @brief Opens a box with the Markdown file @p path (at most 16 MiB), under
 *        @p title (NULL: the file's name). Its relative links are taken
 *        from its directory.
 * @return 0, or -1 with errno (EINVAL, ENOMEM, EFBIG, or what open(2) and
 *         read(2) say).
 */
TUI_API int tui_mddoc_open_file(tui_mddoc *d, const char *title, const char *path);

/**
 * @brief With @p dialog non-zero the box is drawn as a framed dialog centred
 *        in the canvas with a margin of one cell; 0 (the default) fills the
 *        canvas: a title bar, the document, the footer of keys.
 */
TUI_API void tui_mddoc_set_dialog(tui_mddoc *d, int dialog);

/**
 * @brief Gives the box one event.
 * @return The state afterwards.  Events after it closed are ignored.
 */
TUI_API tui_dialog_state tui_mddoc_handle(tui_mddoc *d, const tui_event *ev);

/** @brief Draws the box into @p c (and the contents or the help over it). */
TUI_API void tui_mddoc_render(tui_mddoc *d, tui_canvas c);

/** @brief The file shown, or NULL for a document given as text. */
TUI_API const char *tui_mddoc_path(const tui_mddoc *d);

/** @brief The Markdown view of the document shown (its top line, its lines). */
TUI_API tui_mdview *tui_mddoc_view(tui_mddoc *d);

/** @brief The notice that shows ("Not found: word"), "" when none. */
TUI_API const char *tui_mddoc_notice(const tui_mddoc *d);

/** @brief Frees the box.  Safe after a failed open and twice. */
TUI_API void tui_mddoc_free(tui_mddoc *d);

#ifdef __cplusplus
}
#endif

#endif /* LIBTUIKIT_MDDOC_H */
