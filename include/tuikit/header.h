/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-09 */
/* Public API: tui_header, the top bar: view, program name and a notice area. */

#ifndef LIBTUIKIT_HEADER_H
#define LIBTUIKIT_HEADER_H

/**
 * @file tuikit/header.h
 * @brief The header bar: the view on the left, the program's name on the
 *        right, and between them a notice area for a severe error.
 *
 * Policy "The header carries no statistics, the bottom line carries the
 * keys" (policies/tui-interface-model.md; owner, 2026-11-29): the header
 * holds the view, at most one count or filter, and the program's name, and
 * keeps the space between for a notice.  **The notice is only ever a severe
 * error** (error or fatal), drawn in the scheme's error role: red, bold
 * letters on the bar.  A warning, an information, a progress text or the
 * good result of an action is never shown in the header:
 * tui_header_set_notice() refuses any other style (-1, errno EINVAL, the
 * notice that shows is kept).
 *
 * Warnings and information go to the program's own log.  The program keeps
 * two counts for its Log view and puts them on the Log entry of its main
 * menu (tui_menu_entry, fields @c warnings and @c errors, tuikit/menu.h):
 * the warnings the user has not acknowledged yet, and the errors and fatal
 * errors.  The user acknowledges the warnings by opening the Log view: the
 * program then sets @c warnings to 0 and draws the menu again.  A severe
 * error that needs the user now is also a standing error here.
 *
 * Two kinds of notice, both in the error role:
 *   - a plain one (tui_header_set_notice()) clears on the next key
 *     that reaches tui_header_handle();
 *   - a standing one (tui_header_set_warning(); the name is historical:
 *     it draws a severe error, red, the error role) stays across keys
 *     until tui_header_clear_warning() or until the program sets another
 *     one.  It wins over a plain notice: it replaces one that shows, and
 *     a plain notice set while it stands is not shown.
 *
 * Clipping, when the row is too narrow: the left text is cut first
 * (with an ellipsis, then dropped), then the notice; the name is never
 * cut unless it alone is wider than the row.  See tui_header_init(3).
 */

#include "tuikit/api.h"
#include "tuikit/canvas.h"
#include "tuikit/event.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief What tui_header_handle() did with an event. */
typedef enum tui_header_result {
    TUI_HEADER_IGNORED = 0,   /**< nothing changed; the program uses the key */
    TUI_HEADER_CHANGED        /**< a plain notice was cleared: redraw */
} tui_header_result;

/** @brief The bar.  Plain data: initialise it with tui_header_init(),
 *         do not copy it.  Only @c bar may be set directly. */
typedef struct tui_header {
    tui_style bar;             /**< the bar: the scheme's header role */
    tui_style notice_style;    /* private */
    char      left[256];
    char      right[128];
    char      notice[256];
    int       standing;        /* private: the notice is a standing error */
} tui_header;

/** @brief An empty bar. */
TUI_API void tui_header_init(tui_header *h);

/** @brief The left text (the view, at most one count or filter).
 *         Controls become spaces; NULL or "" clears. */
TUI_API void tui_header_set_left(tui_header *h, const char *text);

/** @brief The right text (the program's name); NULL or "" clears. */
TUI_API void tui_header_set_right(tui_header *h, const char *text);

/**
 * @brief A plain notice of a severe error, cleared by the next key.
 *        @p style must be TUI_STYLE_ERROR (the scheme's error role): the
 *        header shows no warning, information, progress or ok text.  NULL
 *        or "" clears a plain notice, whatever @p style.  Ignored (0)
 *        while a standing error shows.
 * @return 0, or -1 with errno EINVAL: a NULL bar, or a text in any other
 *         style (refused; the notice that shows is kept).
 */
TUI_API int tui_header_set_notice(tui_header *h, const char *text, tui_style style);

/**
 * @brief The same as tui_header_set_notice(), the style given as its role: the
 *        role does not change when the scheme is loaded again.  @p role must
 *        be TUI_ROLE_ERROR for a text; NULL or "" clears a plain notice,
 *        whatever @p role.  Since 0.3.7.
 * @return 0, or -1 with errno EINVAL: a NULL bar, or a text in another role.
 */
TUI_API int tui_header_set_notice_role(tui_header *h, const char *text, tui_role role);

/** @brief A standing severe error (error role; the name is historical):
 *         shown until tui_header_clear_warning() or another one.  NULL or
 *         "" clears it. */
TUI_API void tui_header_set_warning(tui_header *h, const char *text);

/** @brief Clears the standing error (its cause is gone). */
TUI_API void tui_header_clear_warning(tui_header *h);

/** @brief The notice text that shows, "" when none. */
TUI_API const char *tui_header_notice(const tui_header *h);

/** @brief Whether the notice that shows is a standing error. */
TUI_API int tui_header_warning_active(const tui_header *h);

/** @brief A key or paste clears a plain notice (CHANGED); a standing
 *         error and everything else are left (IGNORED). */
TUI_API tui_header_result tui_header_handle(tui_header *h, const tui_event *ev);

/** @brief Draws the bar on the first row of @p c, over its whole width. */
TUI_API void tui_header_render(tui_header *h, tui_canvas c);

/**
 * @brief The bar as plain text for @p cols columns, as render() lays it
 *        out; trailing blanks are not written.
 * @return The bytes written without the NUL, or -1 when @p outsz was too
 *         small (the text is cut, terminated).
 */
TUI_API int tui_header_format(const tui_header *h, int cols, char *out, size_t outsz);

#ifdef __cplusplus
}
#endif

#endif /* LIBTUIKIT_HEADER_H */
