/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* Declarations shared between the library's own sources; not installed. */

#ifndef LIBTUIKIT_INTERNAL_H
#define LIBTUIKIT_INTERNAL_H

/*
 * Shared between the library's own sources; not installed.
 */

#include <stddef.h>
#include <stdint.h>

/* What reaches the terminal, the clock, the files and the environment is
 * declared in src/edge.h, for the edge modules alone; this header holds the
 * pure helpers every module may use. */

/* Whether @p cp is a bidirectional control (U+061C, U+200E/F,
 * U+202A..202E, U+2066..2069): text drawn from an untrusted source drops
 * it, as a terminal that implements bidi would reorder what is around it. */
int tui__cp_is_bidi_control(uint32_t cp);

/* The description shown above the rows of a help dialog (copied), wrapped to
 * at most this many columns.  0, or -1 with errno ENOMEM. */
#define TUI__HELP_TEXT_COLS 64
struct tui_dialog;
int tui__dialog_help_text(struct tui_dialog *d, const char *text);

/* The SGR view's pieces the styled text dialog (TUI-154) uses: the wrap at
 * @p cols (the number of lines, -1 with ENOMEM), the widest line of @p s
 * with the escape sequences taking no column, and the drawing of
 * tui_sgrview_render() with the text's colours dropped when @p mono (its
 * attributes kept: NO_COLOR). */
struct tui_sgrview;
int tui__sgrview_wrap(struct tui_sgrview *sv, int cols);
int tui__sgr_width(const char *s);

int tui__dialog_quickmenu(struct tui_dialog *d, const char *title, const char *const *items, int n,
                          int selected);

/* How long a read loop may poll, given the time as an input (no clock read).
 * @p pending_since is when the held, incomplete sequence last grew (-1: none
 * is held), @p delay_ms the ESC delay, @p deadline the end of the caller's own
 * timeout (-1: none).  TUI__ESC_EXPIRED when the held sequence's delay has run
 * out, else the poll(2) timeout: -1 = no limit, 0 = the deadline has passed. */
#define TUI__ESC_EXPIRED (-2)
int tui__esc_wait(int64_t now, int64_t pending_since, int delay_ms, int64_t deadline);

#include "tuikit/canvas.h"
#include "tuikit/event.h"
#include "tuikit/screen.h"

void tui__sgrview_draw(struct tui_sgrview *sv, tui_canvas c, tui_style st, int mono);

/* The one selection of the library (policies/tui-interface-model.md,
 * "Palette" and "Lists"), drawn by the table, the dialog menus and the
 * fieldset's candidate lists alike (src/selection.c). */

/* The colour depth a terminal advertises by the values of $TERM and
 * $COLORTERM (either NULL when unset): 256 with any COLORTERM or a TERM
 * ending in "256color", 8 for no TERM, dumb, linux, ansi and vt*, else 16.
 * A pure function: the environment is read once, by the screen
 * (tui_screen_colors(3)). */
int tui__colors_of(const char *term, const char *colorterm);

/* The selection's base for a colour depth: a dark blue background at 256
 * and 16 colours, bold at 8. */
tui_style tui__selection_base(int colors);

/* The style of a span: the row's under the span's own, and when
 * @p selected, the selection's @p sel background (a row's own background
 * gives way to it, a span's own does not); text that has no colour of its
 * own is white on it, and a colour that would be lost on the dark blue is
 * its bright variant, in bold: the hue, and so the meaning, stays. */
tui_style tui__selection_compose(tui_style sel, tui_style row, tui_style span, int selected);

/* The style of a focused button: the scheme's selection in bold, and bold
 * reverse video for the built-in selection (what a button always looked
 * like); a style the program set in focus is kept. */
tui_style tui__button_focus(tui_style focus);

/* An input field's style: @p st, when it is the input role's, becomes the
 * input.focus role laid over it when @p focused; any other style is the
 * program's own and is kept. */
tui_style tui__input_style(tui_style st, int focused);

/* Whether @p st is the active scheme's selection role, the default of the
 * widgets' selection styles; any other style is the program's own choice. */
int tui__is_default_selection(tui_style st);

/* The scroll bar (TUI-110): one column at the right edge of a scrolling
 * area, a thin track with a thumb whose size and place show the visible
 * part.  tui__scrollbar_needed(): content longer than the area.
 * tui__scrollbar() draws it in the last column of @p c (the whole area's
 * rows) for @p total lines of which @p visible are shown from line @p top;
 * 1 when drawn.  The caller has already narrowed its text by one column. */
int tui__scrollbar_needed(int total, int visible);
void tui__scrollbar_geometry(int rows, int total, int visible, int top, int *thumb_top,
                             int *thumb_len);
int tui__scrollbar(tui_canvas c, int total, int top, int visible);

/* The movement key an event stands for in a list or a text view: the
 * arrows, the page keys and Home/End themselves, and the workspace's
 * shared letters for them -- j/k, ctrl-f/ctrl-b, g/G
 * (policies/tui-interface-model.md, "Keys that mean the same everywhere").
 * TUI_KEY_CHAR when the event is none of these. */
static inline tui_key tui__nav_key(const tui_event *ev) {
    if (ev->type != TUI_EV_KEY) return TUI_KEY_CHAR;
    if (ev->key != TUI_KEY_CHAR) return ev->mods == 0 ? ev->key : TUI_KEY_CHAR;
    if (ev->mods == TUI_MOD_CTRL) {
        if (ev->cp == 'f') return TUI_KEY_PGDN;
        if (ev->cp == 'b') return TUI_KEY_PGUP;
        return TUI_KEY_CHAR;
    }
    if (ev->mods != 0) return TUI_KEY_CHAR;
    switch (ev->cp) {
    case 'j': return TUI_KEY_DOWN;
    case 'k': return TUI_KEY_UP;
    case 'g': return TUI_KEY_HOME;
    case 'G': return TUI_KEY_END;
    default:  return TUI_KEY_CHAR;
    }
}

/* The step of PgUp/PgDn in every paging widget (TUI-134): the visible rows
 * minus 2, so that 2 lines overlap, and at least 1. */
static inline int tui__page(int rows) { return rows > 2 ? rows - 2 : 1; }

/* The plain text of the Markdown inline @p s (@p n bytes) as the renderer
 * writes it inside a paragraph: markup dropped, a link "text (url)".
 * Appended to @p out; 0, or -1 with errno ENOMEM (src/mdview.c). */
#include "tuikit/buf.h"
int tui__md_inline_plain(const char *s, size_t n, tui_buf *out);

/* What following the link @p target of a document box does, decided from
 * the target and the path of the document shown (@p doc_path; NULL for a
 * text) alone: no file is read (src/mddoc.c).  A "#name" target is a
 * section of the document; a URL, a file that is not Markdown (".md") and a
 * path that leaves the document's directory (absolute, or with a "..") are
 * refused with the reason; any other is a file, its path taken from the
 * directory of @p doc_path, with the section after its '#' (or none).
 * 0, or -1 with errno ENOMEM. */
typedef enum { TUI__LINK_SECTION, TUI__LINK_FILE, TUI__LINK_REFUSED } tui__link_kind;
typedef struct {
    tui__link_kind kind;
    const char    *reason;   /* REFUSED: "Not a local file", "Not a Markdown file", ... */
    char          *path;     /* FILE: malloc'd, the caller's to free */
    const char    *anchor;   /* SECTION, FILE: the section's name (in the target), or NULL */
} tui__link_action;
int tui__mddoc_link_action(const char *target, const char *doc_path, tui__link_action *out);

/* Code spans of a document box drawn in a style of their own (TUI-169): a
 * code span whose whole text is @p text (a blank matching a run of blanks
 * and line breaks, where it wrapped) is drawn in the colour of @p role, with
 * the attributes of the role and @p attrs, on the text's background.  The
 * view description gives its marks their colours and its references the dim
 * attribute this way.  Nothing is copied: @p paint lives as long as the box.
 * Not in the plain fallback (src/mddoc.c). */
#include <stdint.h>
struct tui_mddoc;
typedef struct {
    const char *text;
    int         role;        /* a tui_role */
    uint16_t    attrs;       /* TUI_ATTR_* added to the role's */
} tui__md_paint;
void tui__mddoc_paint(struct tui_mddoc *d, const tui__md_paint *paint, int n);

/* tui_scheme_load() with the three directories given, for the tests. */
#include "tuikit/scheme.h"
int tui__scheme_load_in(const char *user_dir, const char *etc_dir, const char *share_dir,
                        const char *name, tui_scheme *sc, tui_scheme_report *rep);

/* The form's Enter (through its validate), and a copy of a string with spare
 * bytes in front; the form dialog (src/formdialog.c) uses both. */
struct tui_fieldset;
int tui__fieldset_submit(struct tui_fieldset *f);   /* returns the form's state */
char *tui__dup_str_at(size_t hdr, const char *s);

#endif /* LIBTUIKIT_INTERNAL_H */
