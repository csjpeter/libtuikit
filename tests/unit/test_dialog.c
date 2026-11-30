/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* Unit tests of tui_dialog. */

/*
 * Unit tests of tui_dialog: what each kind does with keys, and what it
 * draws -- rendered, fed to libptytest's emulator, compared cell by cell.
 */

#include "test_helpers.h"
#include "tuikit/dialog.h"

#include <errno.h>

int g_tests_run = 0;
int g_tests_failed = 0;

static tui_dialog_state send(tui_dialog *d, const char *keys) {
    tui_decoder dec;
    tui_decoder_init(&dec);
    tui_decoder_feed(&dec, keys, strlen(keys));
    tui_event ev;
    tui_dialog_state st = d->state;
    while (tui_decoder_next(&dec, &ev)) st = tui_dialog_handle(d, &ev);
    if (tui_decoder_timeout(&dec, &ev)) st = tui_dialog_handle(d, &ev);
    tui_decoder_free(&dec);
    return st;
}

typedef struct {
    tui_screen *scr;
    tui_buf     buf;
    PtySession *s;
} Fx;

static int fx_open(Fx *f, int rows, int cols) {
    f->scr = tui_screen_new(rows, cols);
    tui_buf_init(&f->buf);
    f->s = pty_open(cols, rows);
    return (f->scr && f->s) ? 0 : -1;
}

static void fx_draw(Fx *f, tui_dialog *d) {
    tui_canvas all = tui_canvas_of(f->scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_dialog_render(d, all);
    tui_buf_reset(&f->buf);
    tui_screen_render(f->scr, &f->buf);
    pty_feed(f->s, f->buf.data, f->buf.len);
}

static void fx_close(Fx *f) {
    tui_screen_free(f->scr);
    tui_buf_free(&f->buf);
    if (f->s) pty_close(f->s);
}

/* The palette's roles (policies/tui-interface-model.md): the frame in the
 * accent, the focused button and the selected item in the selection. */
static const PtyStyleKey legend[] = {
    { '.', PTY_ATTR_NONE, 0, 0 },
    { 'A', PTY_ATTR_BOLD, PTY_FG_CYAN, PTY_BG_DEFAULT },
    { 'S', PTY_ATTR_BOLD | PTY_ATTR_REVERSE, 0, 0 },     /* a button */
    { 'B', PTY_ATTR_NONE, 97, PTY_COLOR_IDX(17) },         /* a menu row: 256 colours */
    { 'M', PTY_ATTR_BOLD, 97, PTY_COLOR_IDX(17) },         /* its '>' */
    { 0, 0, 0, 0 } };

static void test_message(void) {
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_message(&d, "Note", "Saved."), 0, "create");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "",
        "  ┌─ Note ─────────────────┐",
        "  │                        │",
        "  │ Saved.                 │",
        "  │                        │",
        "  │         [ OK ]         │",
        "  └────────────────────────┘",
        "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    const char *const map[] = { "A"  "........." "SSSSSS" "........." "A", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(5, 2, 1, 26), map, legend);
    ASSERT_EQ_INT(send(&d, "x"), TUI_DIALOG_OPEN, "other keys leave it open");
    ASSERT_EQ_INT(send(&d, " "), TUI_DIALOG_OK, "Space closes it");
    ASSERT_EQ_INT(send(&d, "\x1b"), TUI_DIALOG_OK, "closed stays closed");
    tui_dialog_free(&d);
    tui_dialog_message(&d, "Note", "x");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter closes it");
    tui_dialog_free(&d);
    tui_dialog_message(&d, "Note", "x");
    ASSERT_EQ_INT(send(&d, "\x1b"), TUI_DIALOG_OK, "Esc closes it");
    tui_dialog_free(&d);
    fx_close(&f);
}

static void test_confirm(void) {
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_confirm(&d, "Delete?", "Delete 3 files?", 0), 0, "create");
    ASSERT_EQ_INT(d.answer, 0, "No by default");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "",
        "  ┌─ Delete? ──────────────┐",
        "  │                        │",
        "  │ Delete 3 files?        │",
        "  │                        │",
        "  │    [ Yes ]  [ No  ]    │",
        "  └────────────────────────┘",
        "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    const char *const map_no[] = { "A" "............." "SSSSSSS" "...." "A", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(5, 2, 1, 26), map_no, legend);
    ASSERT_EQ_INT(send(&d, "\x1b[D"), TUI_DIALOG_OPEN, "Left");
    ASSERT_EQ_INT(d.answer, 1, "focus on Yes");
    fx_draw(&f, &d);
    const char *const map_yes[] = { "A" "...." "SSSSSSS" "............." "A", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(5, 2, 1, 26), map_yes, legend);
    send(&d, "\t");
    ASSERT_EQ_INT(d.answer, 0, "Tab moves back to No");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter takes the focused button");
    ASSERT_EQ_INT(d.answer, 0, "answer No");
    tui_dialog_free(&d);

    tui_dialog_confirm(&d, "Q", "Sure?", 0);
    ASSERT_EQ_INT(send(&d, "y"), TUI_DIALOG_OK, "y answers at once");
    ASSERT_EQ_INT(d.answer, 1, "yes");
    tui_dialog_free(&d);
    tui_dialog_confirm(&d, "Q", "Sure?", 1);
    ASSERT_EQ_INT(d.answer, 1, "default yes");
    ASSERT_EQ_INT(send(&d, "N"), TUI_DIALOG_OK, "N answers at once");
    ASSERT_EQ_INT(d.answer, 0, "no");
    tui_dialog_free(&d);
    tui_dialog_confirm(&d, "Q", "Sure?", 1);
    ASSERT_EQ_INT(send(&d, "\x03"), TUI_DIALOG_CANCELLED, "Ctrl-C cancels");
    ASSERT_EQ_INT(d.answer, 0, "a cancelled question is not a yes");
    tui_dialog_free(&d);
    fx_close(&f);
}

static void test_prompt(void) {
    tui_dialog d;
    char buf[32];
    ASSERT_EQ_INT(tui_dialog_prompt(&d, "Rename", "New name:", buf, sizeof(buf), "old.txt"), 0,
                  "create");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "",
        "  ┌─ Rename ───────────────┐",
        "  │                        │",
        "  │ New name:              │",
        "  │                        │",
        "  │ old.txt                │",
        "  └────────────────────────┘",
        "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    int r, c;
    pty_cursor(f.s, &r, &c);
    ASSERT_EQ_INT(r, 5, "cursor in the input line");
    ASSERT_EQ_INT(c, 11, "cursor after the text");
    ASSERT_EQ_INT(send(&d, "\x7f\x7f\x7fmd"), TUI_DIALOG_OPEN, "editing");
    ASSERT_EQ_STR(buf, "old.md", "edited in the caller's buffer");
    ASSERT_EQ_INT(send(&d, "\x04\x04\x04"), TUI_DIALOG_OPEN, "Ctrl-D does not close a prompt");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter confirms");
    tui_dialog_free(&d);
    tui_dialog_prompt(&d, "Rename", NULL, buf, sizeof(buf), NULL);
    ASSERT_EQ_INT(send(&d, "abc\x1b"), TUI_DIALOG_CANCELLED, "Esc cancels");
    tui_dialog_free(&d);
    errno = 0;
    ASSERT_EQ_INT(tui_dialog_prompt(&d, "x", "y", NULL, 4, NULL), -1, "no buffer");
    ASSERT_EQ_INT(errno, EINVAL, "errno");
    fx_close(&f);
}

/* TUI-131: the masked prompt shows one '*' per character, never the text. */
static void test_password(void) {
    tui_dialog d;
    char buf[32];
    ASSERT_EQ_INT(tui_dialog_password(&d, "Password", "Current password:", buf, sizeof(buf)), 0,
                  "create");
    ASSERT_EQ_INT(d.kind, TUI_DIALOG_PASSWORD, "kind");
    Fx f;
    ASSERT(fx_open(&f, 9, 40) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Current password:"), "the explaining line");
    ASSERT_EQ_INT(send(&d, "s3cr\xC3\xA9t"), TUI_DIALOG_OPEN, "typing");
    ASSERT_EQ_STR(buf, "s3cr\xC3\xA9t", "the text is in the caller's buffer");
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "******"), "one star per character (a two-byte one counts once)");
    ASSERT(!pty_screen_contains(f.s, "*******"), "no more stars than characters");
    ASSERT(!pty_screen_contains(f.s, "s3cr"), "the text is never shown");
    ASSERT(!pty_screen_contains(f.s, "t\xC3\xA9"), "not a part of it either");
    int r, c, r0 = -1, c0 = -1;
    pty_cursor(f.s, &r, &c);
    for (int row = 0; row < 9 && r0 < 0; row++)
        for (int col = 0; col < 40; col++)
            if (strcmp(pty_cell_text(f.s, row, col), "*") == 0) {
                r0 = row;
                c0 = col;
                break;
            }
    ASSERT_EQ_INT(r, r0, "the cursor is in the input line");
    ASSERT_EQ_INT(c, c0 + 6, "after the stars");
    send(&d, "\x1b[D\x1b[D");
    fx_draw(&f, &d);
    pty_cursor(f.s, &r, &c);
    ASSERT_EQ_INT(c, c0 + 4, "Left moves the cursor between the stars");
    ASSERT_EQ_INT(send(&d, "\x7f"), TUI_DIALOG_OPEN, "Backspace");
    ASSERT_EQ_STR(buf, "s3c\xC3\xA9t", "edited in the buffer");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter confirms");
    tui_dialog_free(&d);

    /* A line longer than the field scrolls; the cursor stays in it. */
    tui_dialog_password(&d, "P", NULL, buf, sizeof(buf));
    send(&d, "0123456789012345678901234567");
    fx_draw(&f, &d);
    ASSERT(!pty_screen_contains(f.s, "0123"), "a long text is not shown either");
    pty_cursor(f.s, &r, &c);
    ASSERT(c >= 0 && c < 40, "the cursor stays on the screen");
    ASSERT_EQ_INT(send(&d, "\x1b"), TUI_DIALOG_CANCELLED, "Esc cancels");
    tui_dialog_free(&d);

    tui_dialog_password(&d, "P", NULL, buf, sizeof(buf));
    ASSERT_EQ_INT(send(&d, "abc\x03"), TUI_DIALOG_CANCELLED, "Ctrl-C cancels");
    tui_dialog_free(&d);
    errno = 0;
    ASSERT_EQ_INT(tui_dialog_password(&d, "x", "y", NULL, 4), -1, "no buffer");
    ASSERT_EQ_INT(errno, EINVAL, "errno");
    fx_close(&f);
}

static void test_menu(void) {
    static const char *const items[] = { "Open", "Save as\xE2\x80\xA6", "Quit" };
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_menu(&d, "File", items, 3, 1), 0, "create");
    ASSERT_EQ_INT(d.answer, 1, "initial selection");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "", "",
        "        ┌─ File ─────┐",
        "        │   Open     │",
        "        │ > Save as… │",
        "        │   Quit     │",
        "        └────────────┘",
        "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    /* TUI-49: the table's selection: the whole row on the dark blue, the
     * text colour white, '>' in bold in the first column. */
    const char *const map[] = { "A............A", "A.MBBBBBBBBB.A", "A............A", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(3, 8, 3, 14), map, legend);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 4, 10), PTY_COLOR_IDX(17), "'>' on the dark blue");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 4, 19), PTY_COLOR_IDX(17), "to the end of the row");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 12), PTY_COLOR_DEFAULT, "the other rows have none");
    ASSERT_EQ_STR(pty_cell_text(f.s, 4, 10), ">", "the marker");
    send(&d, "\x1b[B");
    ASSERT_EQ_INT(d.answer, 2, "Down");
    send(&d, "\x1b[B");
    ASSERT_EQ_INT(d.answer, 2, "Down at the end");
    send(&d, "\x1b[H");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter chooses");
    ASSERT_EQ_INT(d.answer, 0, "the first item");
    tui_dialog_free(&d);
    tui_dialog_menu(&d, "File", items, 3, 0);
    ASSERT_EQ_INT(send(&d, "\x1b"), TUI_DIALOG_CANCELLED, "Esc cancels");
    tui_dialog_free(&d);
    tui_dialog_menu(&d, "Empty", NULL, 0, 0);
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OPEN, "Enter in an empty menu chooses nothing");
    fx_draw(&f, &d);
    tui_dialog_free(&d);
    ASSERT_EQ_INT(tui_dialog_menu(&d, "x", NULL, 2, 0), -1, "items missing");
    fx_close(&f);
}

/* TUI-1: several rows ticked -- issue-manager's status filter. */
static void test_checklist(void) {
    static const char *const items[] = { "NEW", "APPROVED", "DEVELOPMENT", "CLOSED" };
    const unsigned char initial[] = { 1, 1, 1, 0 };     /* everything but CLOSED */
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_checklist(&d, "Status", items, 4, initial, 0), 0, "create");
    ASSERT_EQ_INT(d.kind, TUI_DIALOG_CHECKLIST, "kind");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "",
        "    ┌─ Status ──────────┐",
        "    │ > [x] NEW         │",
        "    │   [x] APPROVED    │",
        "    │   [x] DEVELOPMENT │",
        "    │   [ ] CLOSED      │",
        "    └───────────────────┘",
        "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    const char *const map[] = { "A.MBBBBBBBBBBBBBBBB.A", "A...................A", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(2, 4, 2, 21), map, legend);

    ASSERT_EQ_INT(send(&d, "\x1b[B "), TUI_DIALOG_OPEN, "Down, Space");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 1), 0, "APPROVED unticked");
    ASSERT_EQ_INT(send(&d, "\x1b[B\x1b[B "), TUI_DIALOG_OPEN, "to CLOSED, Space");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 3), 1, "CLOSED ticked");
    fx_draw(&f, &d);
    const char *const rows[] = { "│   [x] NEW         │", "│   [ ] APPROVED    │",
                                 "│   [x] DEVELOPMENT │", "│ > [x] CLOSED      │", NULL };
    ASSERT_REGION_EQ(f.s, PTY_REGION(2, 4, 4, 21), rows);
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "Enter confirms");
    ASSERT_EQ_INT(d.answer, 3, "answer: the row Enter was pressed on");
    ASSERT(d.checked[0] && !d.checked[1] && d.checked[2] && d.checked[3], "the ticked set");
    ASSERT_EQ_INT(send(&d, " "), TUI_DIALOG_OK, "closed: Space ignored");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 0), 1, "unchanged after close");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 4), 0, "out of range");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, -1), 0, "negative");
    tui_dialog_free(&d);

    /* Cancelled: the caller's set is untouched (the dialog has a copy). */
    unsigned char mine[] = { 0, 1, 0, 0 };
    tui_dialog_checklist(&d, "Status", items, 4, mine, 0);
    ASSERT_EQ_INT(send(&d, "   \x1b"), TUI_DIALOG_CANCELLED, "Space three times, Esc");
    ASSERT(mine[0] == 0 && mine[1] == 1, "caller's set unchanged");
    tui_dialog_free(&d);

    /* No initial set, and an empty list. */
    tui_dialog_checklist(&d, "S", items, 4, NULL, 2);
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 2), 0, "nothing ticked");
    ASSERT_EQ_INT(d.list.selected, 2, "initial selection");
    tui_dialog_free(&d);
    ASSERT_EQ_INT(tui_dialog_checklist(&d, "Empty", NULL, 0, NULL, 0), 0, "empty checklist");
    ASSERT_EQ_INT(send(&d, " \r"), TUI_DIALOG_OPEN, "Space and Enter do nothing");
    fx_draw(&f, &d);
    tui_dialog_free(&d);
    ASSERT_EQ_INT(tui_dialog_checklist(&d, "x", NULL, 3, NULL, 0), -1, "items missing");
    tui_dialog_message(&d, "m", "x");
    ASSERT_EQ_INT(tui_dialog_is_checked(&d, 0), 0, "not a checklist");
    tui_dialog_free(&d);
    ASSERT_EQ_INT(tui_dialog_is_checked(NULL, 0), 0, "NULL");
    fx_close(&f);
}

/* Long text in a small terminal: wrapped, clipped, never outside. */
/* TUI-127: a scrollable text with a scroll bar, closed by Esc, q, Backspace or Enter. */
static void test_text_page_overlap(void) {
    char text[512] = "";
    for (int i = 0; i < 40; i++) {
        char l[16];
        snprintf(l, sizeof l, "r%d\n", i);
        strcat(text, l);
    }
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_text(&d, "Text", text), 0, "create");
    Fx f;
    ASSERT(fx_open(&f, 14, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    int rows = d.body.rows;
    ASSERT(rows > 3, "a view of more than 3 rows");
    ASSERT_EQ_INT(send(&d, "\x1b[6~"), TUI_DIALOG_OPEN, "PgDn");
    ASSERT_EQ_INT(tui_textview_top(&d.body), rows - 2, "PgDn: rows - 2");
    ASSERT_EQ_INT(send(&d, "\x1b[5~"), TUI_DIALOG_OPEN, "PgUp");
    ASSERT_EQ_INT(tui_textview_top(&d.body), 0, "PgUp: the same step back");
    fx_close(&f);
    tui_dialog_free(&d);
}

static void test_text(void) {
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_text(&d, "Text", "a\nb\nc\nd\ne\nf"), 0, "create");
    ASSERT_EQ_INT(d.kind, TUI_DIALOG_TEXT, "its kind");
    Fx f;
    ASSERT(fx_open(&f, 7, 20) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const top[] = {
        "", "    ┌─ Text ───┐", "    │ a       █│", "    │ b       ││", "    │ c       ││",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(f.s, top);
    ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OPEN, "j scrolls");
    ASSERT_EQ_INT(send(&d, "x"), TUI_DIALOG_OPEN, "x does nothing");
    ASSERT_EQ_INT(send(&d, "\x1b[6~"), TUI_DIALOG_OPEN, "PgDn");
    ASSERT_EQ_INT(send(&d, "k"), TUI_DIALOG_OPEN, "k scrolls up");
    ASSERT_EQ_INT(send(&d, "G"), TUI_DIALOG_OPEN, "G: the end");
    fx_draw(&f, &d);
    const char *const bottom[] = {
        "", "    ┌─ Text ───┐", "    │ d       ││", "    │ e       ││", "    │ f       █│",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(f.s, bottom);
    const char *const map[] = { "AAAAAAAAAAAA", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(1, 4, 1, 12), map, legend);
    ASSERT_EQ_INT(send(&d, "\x1b[H"), TUI_DIALOG_OPEN, "Home");
    ASSERT_EQ_INT(send(&d, "\x1b[F"), TUI_DIALOG_OPEN, "End");
    ASSERT_EQ_INT(send(&d, "g"), TUI_DIALOG_OPEN, "g: the top");
    fx_draw(&f, &d);
    ASSERT_SCREEN_EQ(f.s, top);
    tui_dialog_free(&d);

    static const char *const closers[] = { "\x1b", "q", "\x7f", "\r", "\x03" };
    static const char *const what[] = { "Esc", "q", "Backspace", "Enter", "Ctrl-C" };
    for (int i = 0; i < 5; i++) {
        tui_dialog_text(&d, "Text", "a\nb\nc\nd\ne\nf");
        fx_draw(&f, &d);
        ASSERT_EQ_INT(send(&d, closers[i]), TUI_DIALOG_OK, what[i]);
        ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OK, "closed stays closed");
        tui_dialog_free(&d);
    }

    /* Short text: no scroll bar. */
    tui_dialog_text(&d, "Text", "a\nb");
    fx_draw(&f, &d);
    const char *const shortt[] = {
        "", "    ┌─ Text ───┐", "    │ a        │", "    │ b        │",
        "    └──────────┘", "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, shortt);
    ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OPEN, "j on short text");
    tui_dialog_free(&d);
    fx_close(&f);
}

/* TUI-154: a text dialog whose text carries SGR styles.  The box is the one
 * tui_dialog_text() draws for the same words (the escapes take no column),
 * every coloured cell has its colour, and the keys are the same. */
#define STYLED_SIX "\x1b[31mred\x1b[0m\n\x1b[1mbold\x1b[22m \x1b[2mdim\x1b[22m\r\n" \
                   "\x1b[38;2;10;20;30mc\x1b[39m\nd\ne\nf"

static void test_text_styled(void) {
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_text_styled(&d, "Text", STYLED_SIX), 0, "create");
    ASSERT_EQ_INT(d.kind, TUI_DIALOG_TEXT, "the kind of tui_dialog_text");
    Fx f;
    ASSERT(fx_open(&f, 7, 20) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const top[] = {
        "", "    ┌─ Text ───┐", "    │ red     █│", "    │ bold dim││", "    │ c       ││",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(f.s, top);
    /* The same words without the escapes: the same box. */
    tui_dialog p;
    tui_dialog_text(&p, "Text", "red\nbold dim\nc\nd\ne\nf");
    Fx g;
    ASSERT(fx_open(&g, 7, 20) == 0, "fixtures");
    fx_draw(&g, &p);
    ASSERT_SCREEN_EQ(g.s, top);
    fx_close(&g);
    tui_dialog_free(&p);

    const char *const map[] = { "AAAAAAAAAAAA", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(1, 4, 1, 12), map, legend);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6), 31, "red is red");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 8), 31, "to its end");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 3, 6), PTY_FG_DEFAULT, "SGR 0 ended it");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 3, 6), PTY_ATTR_BOLD, "bold");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 3, 10), 0, "the blank between");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 3, 11), PTY_ATTR_DIM, "dim");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 4, 6), PTY_COLOR_RGB(10, 20, 30), "24-bit colour");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 4), PTY_ATTR_BOLD, "the frame keeps its style");

    /* The keys of tui_dialog_text(). */
    ASSERT_EQ_INT(send(&d, "x"), TUI_DIALOG_OPEN, "x does nothing");
    ASSERT_EQ_INT(send(&d, "G"), TUI_DIALOG_OPEN, "G: the end");
    fx_draw(&f, &d);
    const char *const bottom[] = {
        "", "    ┌─ Text ───┐", "    │ d       ││", "    │ e       ││", "    │ f       █│",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(f.s, bottom);
    ASSERT_EQ_INT(send(&d, "k"), TUI_DIALOG_OPEN, "k scrolls up");
    fx_draw(&f, &d);
    ASSERT_ROW_CONTAINS(f.s, 2, "│ c ");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6), PTY_COLOR_RGB(10, 20, 30), "the colour scrolls with its line");
    ASSERT_EQ_INT(send(&d, "g"), TUI_DIALOG_OPEN, "g: the top");
    fx_draw(&f, &d);
    ASSERT_SCREEN_EQ(f.s, top);
    tui_dialog_free(&d);

    static const char *const closers[] = { "\x1b", "q", "\x7f", "\r", "\x03" };
    static const char *const what[] = { "Esc", "q", "Backspace", "Enter", "Ctrl-C" };
    for (int i = 0; i < 5; i++) {
        tui_dialog_text_styled(&d, "Text", STYLED_SIX);
        fx_draw(&f, &d);
        ASSERT_EQ_INT(send(&d, closers[i]), TUI_DIALOG_OK, what[i]);
        ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OK, "closed stays closed");
        tui_dialog_free(&d);
    }

    /* Short: no scroll bar; a long escape does not widen the box. */
    tui_dialog_text_styled(&d, "Text", "\x1b[38;2;200;100;50;1;4ma\x1b[0m\nb");
    fx_draw(&f, &d);
    const char *const shortt[] = {
        "", "    ┌─ Text ───┐", "    │ a        │", "    │ b        │",
        "    └──────────┘", "", "", NULL };
    ASSERT_SCREEN_EQ(f.s, shortt);
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 6), PTY_ATTR_BOLD | PTY_ATTR_UNDERLINE, "attributes");
    tui_dialog_free(&d);

    /* An empty text: the frame alone. */
    tui_dialog_text_styled(&d, "Text", NULL);
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "┌─ Text"), "an empty styled text has its box");
    tui_dialog_free(&d);
    fx_close(&f);
}

/* NO_COLOR (set, not empty): the text keeps its attributes, not its colours. */
static void test_text_styled_no_color(void) {
    tui_dialog d;
    tui_dialog_text_styled(&d, "Text", "\x1b[1;31;44mred\x1b[0m\nplain");
    Fx f;
    ASSERT(fx_open(&f, 7, 20) == 0, "fixtures");
    setenv("NO_COLOR", "1", 1);
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6), PTY_FG_DEFAULT, "NO_COLOR: no foreground");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 6), PTY_BG_DEFAULT, "NO_COLOR: no background");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 6), PTY_ATTR_BOLD, "NO_COLOR: bold stays");
    setenv("NO_COLOR", "", 1);
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6), 31, "an empty NO_COLOR is no NO_COLOR");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 6), 44, "its background");
    unsetenv("NO_COLOR");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6), 31, "colour without NO_COLOR");
    tui_dialog_free(&d);
    fx_close(&f);
}

/* The text replaced while the dialog is open keeps the scroll position. */
static void test_text_set_text(void) {
    tui_dialog d;
    tui_dialog_text_styled(&d, "Text", "a\nb\nc\nd\ne\nf");
    Fx f;
    ASSERT(fx_open(&f, 7, 20) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(send(&d, "jj"), TUI_DIALOG_OPEN, "two down");
    ASSERT_EQ_INT(tui_dialog_set_text(&d, "a\nb\n\x1b[7m>c\x1b[27m\nd\ne\nf"), 0, "replaced");
    fx_draw(&f, &d);
    const char *const kept[] = {
        "", "    ┌─ Text ───┐", "    │ >c      ││", "    │ d       █│", "    │ e       ││",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(f.s, kept);
    ASSERT_EQ_INT(pty_cell_attr(f.s, 2, 6), PTY_ATTR_REVERSE, "the cursor line in reverse");
    ASSERT_EQ_INT(pty_cell_attr(f.s, 3, 6), 0, "the next line plain");
    ASSERT_EQ_INT(tui_dialog_set_text(&d, "u\nv"), 0, "a shorter text");
    fx_draw(&f, &d);
    ASSERT_ROW_CONTAINS(f.s, 2, "│ u ");
    ASSERT_EQ_INT(tui_dialog_set_text(&d, NULL), 0, "no text");
    fx_draw(&f, &d);
    ASSERT(!pty_screen_contains(f.s, "│ u"), "an empty body");
    tui_dialog_free(&d);

    /* The plain text dialog keeps its position the same way. */
    tui_dialog_text(&d, "Text", "a\nb\nc\nd\ne\nf");
    fx_draw(&f, &d);
    send(&d, "jj");
    ASSERT_EQ_INT(tui_dialog_set_text(&d, "a\nb\nC\nd\ne\nf"), 0, "plain replaced");
    fx_draw(&f, &d);
    ASSERT_ROW_CONTAINS(f.s, 2, "│ C ");
    tui_dialog_free(&d);

    /* Only a text dialog has a text to replace. */
    tui_dialog_message(&d, "m", "x");
    errno = 0;
    ASSERT_EQ_INT(tui_dialog_set_text(&d, "y"), -1, "not a text dialog");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    tui_dialog_free(&d);
    errno = 0;
    ASSERT_EQ_INT(tui_dialog_set_text(NULL, "y"), -1, "NULL");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL for NULL");
    ASSERT_EQ_INT(tui_dialog_text_styled(NULL, "t", "x"), -1, "NULL dialog");
    fx_close(&f);
}

static void test_small_terminal(void) {
    tui_dialog d;
    tui_dialog_message(&d, "A rather long title", "This message is far longer than the "
                       "terminal is wide, so it has to be wrapped onto many lines.");
    Fx f;
    ASSERT(fx_open(&f, 6, 16) == 0, "fixtures");
    fx_draw(&f, &d);
    /* TUI-139: a box that cannot show its button whole is not opened. */
    ASSERT_ROW_CONTAINS(f.s, 5, "Terminal too");
    ASSERT(!pty_screen_contains(f.s, "┌"), "no box");
    ASSERT_EQ_INT(send(&d, "\r"), TUI_DIALOG_OK, "the keys still work");
    tui_dialog_free(&d);
    tui_dialog_render(NULL, tui_canvas_of(f.scr));
    tui_dialog_free(NULL);
    ASSERT_EQ_INT(tui_dialog_message(NULL, "x", "y"), -1, "NULL dialog");
    ASSERT_EQ_INT(tui_dialog_handle(NULL, NULL), TUI_DIALOG_CANCELLED, "NULL handle");
    fx_close(&f);
}

/* TUI-12: the help screen of policies/tui-interface-model.md -- a modal
 * overlay, two columns, the keys in bold, any key closes it. */
static void test_help(void) {
    static const char *const keys[] = {
        "?",                "this help",
        "j, \xE2\x86\x93",  "down one row",
        "q",                "back",
    };
    tui_dialog d;
    ASSERT_EQ_INT(tui_dialog_help(&d, "List shortcuts", keys, 3), 0, "create");
    ASSERT_EQ_INT(d.kind, TUI_DIALOG_HELP, "kind");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &d);
    const char *const expect[] = {
        "", "",
        "    ┌─ List shortcuts ───┐",
        "    │ ?     this help    │",
        "    │ j, ↓  down one row │",
        "    │ q     back         │",
        "    └────────────────────┘",
        "", NULL };
    ASSERT_SCREEN_EQ(f.s, expect);
    static const PtyStyleKey help_legend[] = {
        { '.', PTY_ATTR_NONE, 0, 0 },
        { 'A', PTY_ATTR_BOLD, PTY_FG_CYAN, PTY_BG_DEFAULT },      /* the frame */
        { 'K', PTY_ATTR_BOLD, PTY_FG_DEFAULT, PTY_BG_DEFAULT },   /* a key */
        { 0, 0, 0, 0 } };
    const char *const map[] = {
        "AAAAAAAAAAAAAAAAAAAAAA",
        "A.K..................A",
        "A.KKKK...............A",
        "A.K..................A",
        "AAAAAAAAAAAAAAAAAAAAAA", NULL };
    ASSERT_REGION_STYLE(f.s, PTY_REGION(2, 4, 5, 22), map, help_legend);
    int r, c;
    ASSERT_EQ_INT(pty_cursor(f.s, &r, &c), 0, "no cursor in the help");

    /* TUI-18: Esc, q and Backspace go back; other keys do nothing. */
    static const char *const ignored[] = { "j", "x", "\r", " ", "?", "\t", "G", "\x1b[6~" };
    for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++) {
        ASSERT_EQ_INT(send(&d, ignored[i]), TUI_DIALOG_OPEN, "another key leaves it open");
        ASSERT_EQ_INT(d.list.scroll_top, 0, "and it all fits: nothing scrolls");
    }
    ASSERT_EQ_INT(send(&d, "q"), TUI_DIALOG_OK, "q closes it");
    ASSERT_EQ_INT(send(&d, "x"), TUI_DIALOG_OK, "closed stays closed");
    tui_dialog_free(&d);
    static const char *const backs[] = { "\x1b", "\x7f", "\x03" };
    static const char *const what[] = { "Esc closes it", "Backspace closes it", "Ctrl-C closes it" };
    for (int i = 0; i < 3; i++) {
        tui_dialog_help(&d, "Keys", keys, 3);
        fx_draw(&f, &d);
        ASSERT_EQ_INT(send(&d, backs[i]), TUI_DIALOG_OK, what[i]);
        tui_dialog_free(&d);
    }
    tui_dialog_help(&d, "Keys", keys, 3);
    tui_event resize;
    memset(&resize, 0, sizeof(resize));
    resize.type = TUI_EV_RESIZE;
    ASSERT_EQ_INT(tui_dialog_handle(&d, &resize), TUI_DIALOG_OPEN, "not a key: stays open");
    ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OPEN, "never drawn: j does nothing");
    ASSERT_EQ_INT(d.list.scroll_top, 0, "nothing scrolled before it was drawn");
    ASSERT_EQ_INT(send(&d, "\x08"), TUI_DIALOG_OK, "0x08 is Backspace on some terminals: closes");
    tui_dialog_free(&d);

    /* Longer than the screen: the movement keys scroll it, others close. */
    static const char *const many[] = {
        "a", "one", "b", "two", "c", "three", "d", "four", "e", "five", "f", NULL };
    Fx g;
    ASSERT(fx_open(&g, 7, 20) == 0, "fixtures");
    tui_dialog_help(&d, "Many", many, 6);
    fx_draw(&g, &d);
    const char *const top[] = {
        "", "    ┌─ Many ───┐", "    │ a  one  █│", "    │ b  two  ││", "    │ c  three││",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(g.s, top);
    static const struct { const char *keys; int top; const char *what; } moves[] = {
        { "j", 1, "j scrolls a row" },        { "\x1b[B", 2, "Down" },
        { "\x1b[B", 3, "Down to the end" },   { "j", 3, "no further" },
        { "k", 2, "k" },                       { "\x1b[A", 1, "Up" },
        { "G", 3, "G: the end" },              { "g", 0, "g: the top" },
        { "\x1b[6~", 1, "PgDn: a page less two rows, at least one" },
        { "\x1b[5~", 0, "PgUp" },              { "\x1b[F", 3, "End" },
        { "\x1b[H", 0, "Home" },               { "\x06", 1, "ctrl-f" },
        { "\x02", 0, "ctrl-b" },               { "\x1b[A", 0, "Up at the top" },
    };
    for (size_t i = 0; i < sizeof(moves) / sizeof(moves[0]); i++) {
        ASSERT_EQ_INT(send(&d, moves[i].keys), TUI_DIALOG_OPEN, moves[i].what);
        ASSERT_EQ_INT(d.list.scroll_top, moves[i].top, moves[i].what);
    }
    send(&d, "G");
    fx_draw(&g, &d);
    const char *const bottom[] = {
        "", "    ┌─ Many ───┐", "    │ d  four ││", "    │ e  five ││", "    │ f       █│",
        "    └──────────┘", "", NULL };
    ASSERT_SCREEN_EQ(g.s, bottom);
    ASSERT_EQ_INT(send(&d, "x"), TUI_DIALOG_OPEN, "a scrolled help: x does nothing");
    ASSERT_EQ_INT(d.list.scroll_top, 3, "and does not scroll");
    ASSERT_EQ_INT(send(&d, "q"), TUI_DIALOG_OK, "q closes it");
    tui_dialog_free(&d);

    /* A taller screen after scrolling: the window is pulled back in. */
    tui_dialog_help(&d, "Many", many, 6);
    fx_draw(&g, &d);
    send(&d, "G");
    Fx big;
    ASSERT(fx_open(&big, 10, 20) == 0, "fixtures");
    fx_draw(&big, &d);
    ASSERT_EQ_INT(d.list.scroll_top, 0, "everything fits: from the top");
    ASSERT_EQ_INT(send(&d, "j"), TUI_DIALOG_OPEN, "j does not close it");
    ASSERT_EQ_INT(d.list.scroll_top, 0, "nor scrolls what fits");
    ASSERT_EQ_INT(send(&d, "\x7f"), TUI_DIALOG_OK, "Backspace closes it");
    tui_dialog_free(&d);
    fx_close(&big);

    /* No rows; errors. */
    tui_dialog_help(&d, "Nothing", NULL, 0);
    fx_draw(&g, &d);
    ASSERT_EQ_INT(send(&d, " "), TUI_DIALOG_OPEN, "an empty help: Space does nothing");
    ASSERT_EQ_INT(send(&d, "\x1b"), TUI_DIALOG_OK, "Esc closes it");
    tui_dialog_free(&d);
    errno = 0;
    ASSERT_EQ_INT(tui_dialog_help(&d, "x", NULL, 2), -1, "pairs missing");
    ASSERT_EQ_INT(errno, EINVAL, "errno");
    ASSERT_EQ_INT(tui_dialog_help(&d, "x", keys, -1), -1, "negative count");
    ASSERT_EQ_INT(tui_dialog_help(NULL, "x", keys, 1), -1, "no dialog");
    fx_close(&g);
    fx_close(&f);
}

static void set_env(const char *name, const char *value) {
    if (value) setenv(name, value, 1);
    else unsetenv(name);
}

/* TUI-49: the selection of a menu follows the colour depth like the
 * table's, and a focus style the program set is its own choice. */
static void test_menu_selection_depth_and_own_style(void) {
    static const char *const items[] = { "Open", "Quit" };
    const char *oterm = getenv("TERM"), *oct = getenv("COLORTERM");
    char saveterm[64] = "", savect[64] = "";
    int hadterm = oterm != NULL, hadct = oct != NULL;
    if (oterm) snprintf(saveterm, sizeof(saveterm), "%s", oterm);
    if (oct) snprintf(savect, sizeof(savect), "%s", oct);
    Fx f;
    ASSERT(fx_open(&f, 6, 30) == 0, "fixtures");
    tui_dialog d;

    set_env("COLORTERM", NULL);
    set_env("TERM", "screen");                       /* 16 colours */
    tui_dialog_menu(&d, "M", items, 2, 0);
    fx_draw(&f, &d);
    char desc[160];
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 12), PTY_BG_BLUE, "16 colours: blue background");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 12), PTY_BG_DEFAULT, "other row: none");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 14), "O", "text from the third column");
    tui_dialog_free(&d);

    set_env("TERM", "linux");                        /* 8 colours: bold only */
    tui_dialog_menu(&d, "M", items, 2, 1);
    fx_draw(&f, &d);
    ASSERT_EQ_INT(pty_cell_bg(f.s, 3, 14), PTY_BG_DEFAULT, "8 colours: no background");
    ASSERT_EQ_STR(pty_cell_text(f.s, 3, 12), ">", "the marker is the selection");
    pty_cell_describe(f.s, 3, 14, desc, sizeof(desc));
    ASSERT(strstr(desc, "bold") != NULL, "8 colours: bold");
    ASSERT(strstr(desc, "reverse") == NULL, "8 colours: not reverse video");
    tui_dialog_free(&d);

    /* The program's own focus style is kept, with the same layout. */
    set_env("TERM", "xterm-256color");
    tui_dialog_menu(&d, "M", items, 2, 0);
    d.focus = tui_style_make(TUI_RED, TUI_COLOR_DEFAULT, TUI_ATTR_UNDERLINE);
    fx_draw(&f, &d);
    pty_cell_describe(f.s, 2, 14, desc, sizeof(desc));
    ASSERT(strstr(desc, "underline") != NULL, "own style: underline");
    ASSERT(strstr(desc, "red") != NULL, "own style: red");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 2, 14), PTY_BG_DEFAULT, "own style: no dark blue");
    ASSERT_EQ_STR(pty_cell_text(f.s, 2, 12), ">", "own style: same marker");
    tui_dialog_free(&d);

    set_env("TERM", hadterm ? saveterm : NULL);
    set_env("COLORTERM", hadct ? savect : NULL);
    fx_close(&f);
}

/* ── TUI-139: the layout of the message, the question and the prompts ── */

static int blank_cell(const char *t) { return !t || !*t || strcmp(t, " ") == 0; }

/* The box on the screen: its corners; -1 when there is none. */
static int find_box(PtySession *s, int rows, int cols, int *r0, int *c0, int *r1, int *c1) {
    *r0 = *c0 = *r1 = *c1 = -1;
    for (int r = 0; r < rows && *r0 < 0; r++)
        for (int c = 0; c < cols; c++)
            if (strcmp(pty_cell_text(s, r, c), "┌") == 0) { *r0 = r; *c0 = c; break; }
    if (*r0 < 0) return -1;
    for (int c = *c0; c < cols; c++)
        if (strcmp(pty_cell_text(s, *r0, c), "┐") == 0) { *c1 = c; break; }
    for (int r = *r0; r < rows; r++)
        if (strcmp(pty_cell_text(s, r, *c0), "└") == 0) { *r1 = r; break; }
    return *c1 < 0 || *r1 < 0 ? -1 : 0;
}

static void check_layout(const char *text, int cols, int want_inner, int want_lines, int want_x) {
    tui_dialog d;
    const int rows = 24;
    ASSERT_EQ_INT(tui_dialog_message(&d, "Note", text), 0, "create");
    Fx f;
    ASSERT(fx_open(&f, rows, cols) == 0, "fixtures");
    fx_draw(&f, &d);
    int r0, c0, r1, c1;
    ASSERT_EQ_INT(find_box(f.s, rows, cols, &r0, &c0, &r1, &c1), 0, "the box is drawn");
    int w = want_inner + 4, h = 2 + 1 + want_lines + 1 + 1;
    ASSERT_EQ_INT(c1 - c0 + 1, w, "width: by the text, 40 to 70, never wider than the screen less 4");
    ASSERT(w <= cols - 4, "at least two cells either side");
    ASSERT_EQ_INT(c0, (cols - w) / 2, "centred across");
    ASSERT_EQ_INT(r1 - r0 + 1, h, "height: by the content");
    ASSERT_EQ_INT(r0, (rows - h) * 2 / 5, "a little above the middle");
    for (int r = r0 + 1; r < r1; r++) {
        ASSERT_EQ_STR(pty_cell_text(f.s, r, c0), "│", "left border");
        ASSERT_EQ_STR(pty_cell_text(f.s, r, c1), "│", "right border");
        ASSERT(blank_cell(pty_cell_text(f.s, r, c0 + 1)), "one blank cell inside the left border");
    }
    for (int c = c0 + 1; c < c1; c++) {
        ASSERT(blank_cell(pty_cell_text(f.s, r0 + 1, c)), "a blank row under the top border");
        ASSERT(blank_cell(pty_cell_text(f.s, r1 - 2, c)), "a blank row above the buttons");
    }
    /* the button, centred in the room between the margins */
    int at = -1;
    for (int c = c0; c <= c1; c++)
        if (strcmp(pty_cell_text(f.s, r1 - 1, c), "[") == 0) at = c;
    ASSERT_EQ_INT(at, c0 + 2 + (want_inner - 6) / 2, "[ OK ] centred in the last row");
    int xs = 0;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++)
            if (strcmp(pty_cell_text(f.s, r, c), "x") == 0) xs++;
    ASSERT_EQ_INT(xs, want_x, "no letter of a long word is lost");
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++)
            if (r < r0 || r > r1 || c < c0 || c > c1)
                ASSERT(blank_cell(pty_cell_text(f.s, r, c)), "nothing outside the box");
    tui_dialog_free(&d);
    fx_close(&f);
}

static void test_layout_widths(void) {
    static const char five[] = "Line one\nLine two\nLine three\nLine four\nLine five";
    char word[101];
    memset(word, 'x', 100);
    word[100] = '\0';
    static const int widths[] = { 60, 80, 200 };
    for (int i = 0; i < 3; i++) {
        int cols = widths[i];
        int room = cols - 8;
        check_layout("Saved.", cols, 40, 1, 0);
        check_layout(five, cols, 40, 5, 0);
        int inner = room < 70 ? room : 70;
        check_layout(word, cols, inner, (100 + inner - 1) / inner, 100);
    }
}

/* A description taller than the box scrolls; the buttons stay. */
static void test_layout_scroll_and_small(void) {
    static const char five[] = "Line one\nLine two\nLine three\nLine four\nLine five";
    tui_dialog d;
    Fx f;
    tui_dialog_message(&d, "Note", five);
    ASSERT(fx_open(&f, 8, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Line one"), "the first line");
    ASSERT(!pty_screen_contains(f.s, "Line two"), "the rest scrolls");
    ASSERT(pty_screen_contains(f.s, "[ OK ]"), "the button stays");
    ASSERT_EQ_INT(send(&d, "\x1b[B"), TUI_DIALOG_OPEN, "Down scrolls");
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Line two"), "the next line");
    ASSERT(pty_screen_contains(f.s, "[ OK ]"), "the button stays");
    tui_dialog_free(&d);
    fx_close(&f);

    /* Not even one text row fits: the box is not opened, a line says so. */
    tui_dialog_confirm(&d, "Q", five, 0);
    ASSERT(fx_open(&f, 6, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT(!pty_screen_contains(f.s, "┌"), "no box");
    ASSERT_ROW_CONTAINS(f.s, 5, "Terminal too small");
    tui_dialog_free(&d);
    fx_close(&f);

    /* Too narrow. */
    tui_dialog_message(&d, "Q", "x");
    ASSERT(fx_open(&f, 12, 18) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT(!pty_screen_contains(f.s, "┌"), "no box");
    ASSERT_ROW_CONTAINS(f.s, 11, "Terminal too");
    tui_dialog_free(&d);
    fx_close(&f);

    /* The question's description scrolls too. */
    tui_dialog_confirm(&d, "Q", five, 0);
    ASSERT(fx_open(&f, 8, 60) == 0, "fixtures");
    fx_draw(&f, &d);
    ASSERT_EQ_INT(send(&d, "\x1b[B"), TUI_DIALOG_OPEN, "Down scrolls");
    fx_draw(&f, &d);
    ASSERT(pty_screen_contains(f.s, "Line two"), "the next line");
    ASSERT(pty_screen_contains(f.s, "[ Yes ]  [ No  ]"), "the buttons together");
    tui_dialog_free(&d);
    fx_close(&f);
}

static const TestCase tests[] = {
    TEST_CASE(test_menu_selection_depth_and_own_style),
    TEST_CASE(test_message),
    TEST_CASE(test_confirm),
    TEST_CASE(test_prompt),
    TEST_CASE(test_password),
    TEST_CASE(test_menu),
    TEST_CASE(test_checklist),
    TEST_CASE(test_help),
    TEST_CASE(test_text),
    TEST_CASE(test_text_page_overlap),
    TEST_CASE(test_text_styled),
    TEST_CASE(test_text_styled_no_color),
    TEST_CASE(test_text_set_text),
    TEST_CASE(test_small_terminal),
    TEST_CASE(test_layout_widths),
    TEST_CASE(test_layout_scroll_and_small),
};

int main(int argc, char **argv) {
    setenv("TERM", "xterm-256color", 1);   /* the depth the picture tests expect */
    unsetenv("COLORTERM");
    return RUN_SUITE("dialog", tests, 50, 60);
}
