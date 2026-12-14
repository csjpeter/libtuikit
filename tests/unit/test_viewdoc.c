/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-21 */
/* Unit tests of tui_viewdoc: the page, the description, the keys, the check of the columns. */

#include "test_helpers.h"
#include "faults.h"
#include "tuikit/viewdoc.h"

#include <errno.h>

int g_tests_run = 0;
int g_tests_failed = 0;

static const tui_table_col TCOLS[] = {
    { "#", 3, 0, TUI_ALIGN_RIGHT, 0, 0, 0 },
    { NULL, 2, 0, TUI_ALIGN_LEFT, 0, 0, 0 },          /* a mark column: no title */
    { "KEY", 8, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
    { "TITLE", 20, 1, TUI_ALIGN_LEFT, 0, 0, 0 },
};
static const tui_viewdoc_col DCOLS[] = {
    { "#", "place in the order" },
    { "KEY", "the ticket" },
    { "TITLE", "the title" },
};
static const char *const KEYS[] = { "Enter", "open the row", "p", "set the priority" };
static const char *const COMMON[] = { "?", "this page", "Esc", "back" };
static const tui_viewdoc VIEW = { "Queue", "The plan of the autopilot.", DCOLS, 3, KEYS, 2 };

static tui_event key(uint32_t cp) {
    tui_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_KEY;
    ev.key = TUI_KEY_CHAR;
    ev.cp = cp;
    return ev;
}

static tui_event special(tui_key k) {
    tui_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = TUI_EV_KEY;
    ev.key = k;
    return ev;
}

static tui_dialog_state press(tui_viewdoc_page *p, uint32_t cp) {
    tui_event ev = key(cp);
    return tui_viewdoc_handle(p, &ev);
}

typedef struct { tui_screen *scr; tui_buf buf; PtySession *s; } Fx;

static int fx_open(Fx *f, int rows, int cols) {
    f->scr = tui_screen_new(rows, cols);
    tui_screen_set_colors(f->scr, 256);   /* the depth the pictures are drawn for, not $TERM */
    tui_screen_set_no_color(f->scr, 0);
    tui_buf_init(&f->buf);
    f->s = pty_open(cols, rows);
    return (f->scr && f->s) ? 0 : -1;
}

static void fx_draw(Fx *f, tui_viewdoc_page *p) {
    tui_canvas all = tui_canvas_of(f->scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_viewdoc_render(p, all);
    tui_buf_reset(&f->buf);
    tui_screen_render(f->scr, &f->buf);
    pty_feed(f->s, f->buf.data, f->buf.len);
}

static void fx_close(Fx *f) {
    tui_screen_free(f->scr);
    tui_buf_free(&f->buf);
    if (f->s) pty_close(f->s);
}

static void test_text(void) {
    char out[400];
    int n = tui_viewdoc_text(&VIEW, out, sizeof out);
    ASSERT_EQ_STR(out,
        "The plan of the autopilot.\n"
        "\n"
        "#      place in the order\n"
        "KEY    the ticket\n"
        "TITLE  the title", "the statement, a blank line, a line for each column");
    ASSERT_EQ_INT(n, (int)strlen(out), "the length");
    ASSERT_EQ_INT(tui_viewdoc_text(&VIEW, NULL, 0), n, "the length alone");
    char small[10];
    ASSERT_EQ_INT(tui_viewdoc_text(&VIEW, small, sizeof small), n, "cut: the full length");
    ASSERT_EQ_STR(small, "The plan ", "cut and terminated");
    tui_viewdoc none = { "Text", "Only a statement.", NULL, 0, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_text(&none, out, sizeof out), 17, "no columns");
    ASSERT_EQ_STR(out, "Only a statement.", "the statement alone");
    tui_viewdoc blank = { NULL, NULL, NULL, 0, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_text(&blank, out, sizeof out), 0, "nothing");
    tui_viewdoc_col nul[] = { { NULL, NULL } };
    tui_viewdoc nulv = { "x", "s", nul, 1, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_text(&nulv, out, sizeof out), 5, "an empty column entry");
    ASSERT_EQ_INT(tui_viewdoc_text(NULL, out, sizeof out), -1, "no view");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    tui_viewdoc badv = { "x", "s", NULL, 1, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_text(&badv, out, sizeof out), -1, "columns missing");
    tui_viewdoc badk = { "x", "s", NULL, 0, NULL, 1 };
    ASSERT_EQ_INT(tui_viewdoc_text(&badk, out, sizeof out), -1, "keys missing");
    tui_viewdoc negc = { "x", "s", DCOLS, -1, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_text(&negc, out, sizeof out), -1, "negative columns");
    tui_viewdoc negk = { "x", "s", NULL, 0, KEYS, -1 };
    ASSERT_EQ_INT(tui_viewdoc_text(&negk, out, sizeof out), -1, "negative keys");
    ASSERT_EQ_INT(tui_viewdoc_text(&VIEW, NULL, 5), -1, "no buffer");
}

static void test_page(void) {
    tui_viewdoc_page p;
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open");
    ASSERT_EQ_INT(p.state, TUI_DIALOG_OPEN, "open state");
    ASSERT_EQ_INT(p.help.nitems, 6, "two headings, two keys of the view, two of every view");
    Fx f;
    ASSERT(fx_open(&f, 20, 70) == 0, "fixtures");
    fx_draw(&f, &p);
    ASSERT(pty_screen_contains(f.s, "Queue help"), "the title");
    ASSERT(pty_screen_contains(f.s, "Press d: what this view is and what each column means."),
           "the first line reminds of d");
    ASSERT(pty_screen_contains(f.s, "This view"), "the heading of the view's keys");
    ASSERT(pty_screen_contains(f.s, "set the priority"), "a key of the view");
    ASSERT(pty_screen_contains(f.s, "Every view"), "the heading of every view");
    ASSERT(pty_screen_contains(f.s, "this page"), "a key of every view");
    ASSERT(!pty_screen_contains(f.s, "place in the order"), "the columns are not on the page");

    ASSERT_EQ_INT(press(&p, 'x'), TUI_DIALOG_OPEN, "another key does nothing");
    ASSERT_EQ_INT(press(&p, 'd'), TUI_DIALOG_OPEN, "d opens the description");
    ASSERT_EQ_INT(p.in_desc, 1, "in the description");
    fx_close(&f);
    ASSERT(fx_open(&f, 20, 70) == 0, "fixtures");
    fx_draw(&f, &p);
    ASSERT(pty_screen_contains(f.s, "Queue view"), "the title of the dialog");
    ASSERT(pty_screen_contains(f.s, "The plan of the autopilot."), "the statement");
    ASSERT(pty_screen_contains(f.s, "\xE2\x94\x82#  "), "the first column's term alone on its line (narrow)");
    ASSERT(pty_screen_contains(f.s, "\xE2\x94\x82    place in the order"), "its definition indented by 4");
    ASSERT(pty_screen_contains(f.s, "\xE2\x94\x82    the title"), "the last column's definition");
    ASSERT(!pty_screen_contains(f.s, "Press d"), "a dialog of its own");
    ASSERT_EQ_INT(press(&p, 'd'), TUI_DIALOG_OPEN, "d in the description does nothing");
    tui_event esc = special(TUI_KEY_ESC);
    ASSERT_EQ_INT(tui_viewdoc_handle(&p, &esc), TUI_DIALOG_OK, "Esc closes it, and the page with it");
    ASSERT_EQ_INT(press(&p, 'd'), TUI_DIALOG_OK, "closed stays closed");
    fx_close(&f);
    tui_viewdoc_free(&p);

    /* Esc, q and Backspace close the page itself. */
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open again");
    ASSERT_EQ_INT(tui_viewdoc_handle(&p, &esc), TUI_DIALOG_OK, "Esc closes the page");
    tui_viewdoc_free(&p);
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open again");
    ASSERT_EQ_INT(press(&p, 'q'), TUI_DIALOG_OK, "q closes the page");
    tui_viewdoc_free(&p);
    /* q closes the description too. */
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, NULL, 0), 0, "open without the common keys");
    ASSERT_EQ_INT(p.help.nitems, 4, "two headings and the keys of the view");
    press(&p, 'd');
    ASSERT_EQ_INT(press(&p, 'q'), TUI_DIALOG_OK, "q closes the description");
    tui_viewdoc_free(&p);
    tui_viewdoc_free(&p);   /* twice is safe */
}

static void test_search_keeps_d(void) {
    tui_viewdoc_page p;
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open");
    press(&p, '/');
    ASSERT_EQ_INT(press(&p, 'd'), TUI_DIALOG_OPEN, "a d typed in the search");
    ASSERT_EQ_INT(p.in_desc, 0, "does not open the description");
    Fx f;
    ASSERT(fx_open(&f, 20, 70) == 0, "fixtures");
    fx_draw(&f, &p);
    ASSERT(pty_screen_contains(f.s, "describe") == 0, "the search narrowed the keys to those with d");
    ASSERT(pty_screen_contains(f.s, "Queue help"), "still the page");
    tui_event enter = special(TUI_KEY_ENTER);
    tui_viewdoc_handle(&p, &enter);                 /* leaves the line, keeps the list */
    ASSERT_EQ_INT(press(&p, 'd'), TUI_DIALOG_OPEN, "d outside the line");
    ASSERT_EQ_INT(p.in_desc, 1, "opens the description");
    fx_close(&f);
    tui_viewdoc_free(&p);
}

static void test_arguments(void) {
    tui_viewdoc_page p;
    ASSERT_EQ_INT(tui_viewdoc_open(NULL, &VIEW, COMMON, 2), -1, "no page");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_viewdoc_open(&p, NULL, COMMON, 2), -1, "no view");
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, NULL, 2), -1, "common keys missing");
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, -1), -1, "negative count");
    tui_viewdoc unnamed = { NULL, NULL, NULL, 0, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &unnamed, NULL, 0), 0, "a view with nothing registered");
    tui_viewdoc_free(&p);
    tui_viewdoc_free(NULL);
    tui_screen *scr = tui_screen_new(2, 2);
    tui_viewdoc_render(NULL, tui_canvas_of(scr));
    tui_screen_free(scr);
    tui_event ev = key('d');
    ASSERT_EQ_INT(tui_viewdoc_handle(NULL, &ev), TUI_DIALOG_CANCELLED, "no page");
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open");
    ASSERT_EQ_INT(tui_viewdoc_handle(&p, NULL), TUI_DIALOG_CANCELLED, "no event");
    tui_viewdoc_free(&p);
}

static void test_check(void) {
    char msg[200];
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, TCOLS, 4, msg, sizeof msg), 0, "they agree; the mark is left out");
    ASSERT_EQ_STR(msg, "", "and says nothing");
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, TCOLS, 3, msg, sizeof msg), -1, "a described column is gone");
    ASSERT_EQ_STR(msg, "description of column \"TITLE\" has no column", "which one");
    tui_viewdoc less = { "Queue", "s", DCOLS, 2, KEYS, 2 };
    ASSERT_EQ_INT(tui_viewdoc_check(&less, TCOLS, 4, msg, sizeof msg), -1, "a column is not described");
    ASSERT_EQ_STR(msg, "column \"TITLE\" is not described", "which one");
    tui_viewdoc_col swapped[] = { DCOLS[0], DCOLS[2], DCOLS[1] };
    tui_viewdoc sw = { "Queue", "s", swapped, 3, KEYS, 2 };
    ASSERT_EQ_INT(tui_viewdoc_check(&sw, TCOLS, 4, msg, sizeof msg), -1, "another order");
    ASSERT_EQ_STR(msg, "column \"KEY\" is described as \"TITLE\"", "which one");
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, TCOLS, 3, NULL, 0), -1, "no message wanted");
    ASSERT_EQ_INT(tui_viewdoc_check(&less, TCOLS, 4, NULL, 0), -1, "no message wanted, a column missing");
    ASSERT_EQ_INT(tui_viewdoc_check(&sw, TCOLS, 4, NULL, 0), -1, "no message wanted, another order");
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, TCOLS, 4, NULL, 0), 0, "no message wanted, agreeing");
    tui_table_col blank[] = { { "", 1, 0, TUI_ALIGN_LEFT, 0, 0, 0 } };
    tui_viewdoc none = { "x", "s", NULL, 0, NULL, 0 };
    ASSERT_EQ_INT(tui_viewdoc_check(&none, blank, 1, msg, sizeof msg), 0, "an empty title is a mark column");
    ASSERT_EQ_INT(tui_viewdoc_check(NULL, TCOLS, 4, msg, sizeof msg), -1, "no view");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, NULL, 2, msg, sizeof msg), -1, "no columns");
    ASSERT_EQ_INT(tui_viewdoc_check(&VIEW, TCOLS, -1, msg, sizeof msg), -1, "negative count");
}

/* ── the description as Markdown, the optional parts (TUI-169) ───────── */

static const tui_table_col RCOLS[] = {
    { "CTR", 4, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
    { "State", 8, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
    { "", 8, 0, TUI_ALIGN_LEFT, 0, 0, 0 },
};
static const tui_viewdoc_col RDOC[] = {
    { "CTR", "Whether the code and test review ran. It runs when the machine is idle." },
    { "State", "Where the ticket stands, as the tracker says it: open, in work or closed." },
    { "", "A job the user added, with its own text." },
};
static const tui_viewdoc_mark RMARKS[] = {
    { "\xE2\x9C\x93", "reviewed", TUI_ROLE_OK },
    { "N", "never reviewed", TUI_ROLE_ERROR },
    { "wait", "waits for a place", TUI_ROLE_WARNING },
};
static const tui_viewdoc_more RMORE[] = {
    { "Code and Test Review", RMARKS, 3, "A review finds what the gate does not.",
      "policies/code-test-review.md", NULL },
    { NULL, NULL, 0, NULL, NULL, NULL },
    { NULL, NULL, 0, NULL, NULL, "System job" },
};
static const tui_viewdoc RVIEW = { "Review", "The review state of each project.", RDOC, 3, KEYS, 2 };

static void test_markdown(void) {
    char out[2000];
    int n = tui_viewdoc_markdown(&RVIEW, RMORE, out, sizeof out);
    ASSERT_EQ_STR(out,
        "The review state of each project.\n"
        "\n"
        "CTR\n"
        ": **C**ode and **T**est **R**eview\n"
        ": Whether the code and test review ran.\n"
        ": `\xE2\x9C\x93` reviewed\n"
        ": `N` never reviewed\n"
        ": `wait` waits for a place\n"
        ": It runs when the machine is idle. A review finds what the gate does not.\n"
        ": `policies/code-test-review.md`\n"
        "\n"
        "\n"
        "State\n"
        ": Where the ticket stands, as the tracker says it: open, in work or closed.\n"
        "\n"
        "\n"
        "System job\n"
        ": A job the user added, with its own text.\n",
        "term, expansion, summary, legend, the rest and the detail, the reference");
    ASSERT_EQ_INT(n, (int)strlen(out), "the length");
    ASSERT_EQ_INT(tui_viewdoc_markdown(&RVIEW, RMORE, NULL, 0), n, "the length alone");
    char small[8];
    ASSERT_EQ_INT(tui_viewdoc_markdown(&RVIEW, RMORE, small, sizeof small), n, "cut: the full length");
    ASSERT_EQ_STR(small, "The rev", "cut and terminated");

    /* The text alone: the same hanging form, nothing for a program to change. */
    ASSERT(tui_viewdoc_markdown(&VIEW, NULL, out, sizeof out) > 0, "no optional parts");
    ASSERT_EQ_STR(out,
        "The plan of the autopilot.\n\n\\#\n: place in the order\n\n\nKEY\n: the ticket\n\n\nTITLE\n: the title\n",
        "a term and its text for each column; a '#' title escaped");

    /* What a program writes is shown as it is: the Markdown characters escaped. */
    static const tui_viewdoc_col odd[] = {
        { "1. *x*", "a `b` [c](d) _e_ \\ f\nnext" },
        { "- Prio.", NULL },
    };
    static const tui_viewdoc_mark tick[] = { { "a`b", NULL, 0 } };
    static const tui_viewdoc_more om[] = {
        { "Prio", tick, 1, NULL, NULL, NULL },
        { "Priority", NULL, 0, "", "", NULL },
    };
    tui_viewdoc ov = { "Odd", "# not a heading\n  > nor a quote\n12. nor a list", odd, 2, NULL, 0 };
    ASSERT(tui_viewdoc_markdown(&ov, om, out, sizeof out) > 0, "odd texts");
    ASSERT_EQ_STR(out,
        "\\# not a heading\n\\> nor a quote\n12\\. nor a list\n\n"
        "1\\. \\*x\\*\n: Prio\n: a \\`b\\` \\[c\\](d) \\_e\\_ \\\\ f next\n: `a'b` \n\n\n"
        "\\- Prio.\n: **Prio**rity\n",
        "escaped; a letter not found marks nothing; the backtick of a mark a quote");
    tui_viewdoc_col sweep[] = { { "SWEEP", "" } };
    tui_viewdoc_more sm[] = { { "The sweep of the finished tickets", NULL, 0, NULL, NULL, NULL } };
    tui_viewdoc sv = { NULL, NULL, sweep, 1, NULL, 0 };
    ASSERT(tui_viewdoc_markdown(&sv, sm, out, sizeof out) > 0, "a short name");
    ASSERT_EQ_STR(out, "\n\nSWEEP\n: The **sweep** of the finished tickets\n",
                  "a short name that is no abbreviation says what it means");
    ASSERT_EQ_INT(tui_viewdoc_markdown(NULL, NULL, out, sizeof out), -1, "no view");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_viewdoc_markdown(&VIEW, NULL, NULL, 4), -1, "no buffer");
}

/* The description of RVIEW drawn at rows x cols. */
static void draw_desc(Fx *f, tui_viewdoc_page *p, int rows, int cols) {
    ASSERT(fx_open(f, rows, cols) == 0, "fixtures");
    ASSERT_EQ_INT(tui_viewdoc_open(p, &RVIEW, COMMON, 2), 0, "open");
    tui_viewdoc_set_more(p, RMORE);
    ASSERT_EQ_INT(press(p, 'd'), TUI_DIALOG_OPEN, "d");
    fx_draw(f, p);
}

/* The mark at (row, col) in its colour, the reference dim. */
static void legend_colours(Fx *f, int row, int col) {
    ASSERT_CELL_TEXT(f->s, row, col, "\xE2\x9C\x93");
    ASSERT_EQ_INT(pty_cell_fg(f->s, row, col), PTY_FG_GREEN, "the tick in the colour of ok");
    ASSERT_CELL_TEXT(f->s, row + 1, col, "N");
    ASSERT_EQ_INT(pty_cell_fg(f->s, row + 1, col), PTY_FG_RED, "N in the colour of an error");
    ASSERT(pty_cell_fg(f->s, row + 2, col) != PTY_FG_YELLOW, "wait not in the colour of code");
    ASSERT_EQ_INT(pty_cell_fg(f->s, row, col + 6), PTY_FG_DEFAULT, "the meaning in the text's colour");
}

static void test_description_wide(void) {
    Fx f;
    tui_viewdoc_page p;
    draw_desc(&f, &p, 30, 120);
    const char *V = "\xE2\x94\x82";
    char want[200];
    snprintf(want, sizeof want, "%sCTR           Code and Test Review", V);
    ASSERT(pty_row_contains(f.s, 4, want), "the term, its expansion beside it");
    snprintf(want, sizeof want, "%s              Whether the code and test review ran.", V);
    ASSERT(pty_row_contains(f.s, 5, want), "the summary at the definition column");
    snprintf(want, sizeof want, "%s              \xE2\x9C\x93     reviewed", V);
    ASSERT(pty_row_contains(f.s, 6, want), "the legend, aligned");
    snprintf(want, sizeof want, "%s              wait  waits for a place", V);
    ASSERT(pty_row_contains(f.s, 8, want), "the widest mark");
    snprintf(want, sizeof want, "%s              It runs when the machine is idle. A review finds what the gate does not.", V);
    ASSERT(pty_row_contains(f.s, 9, want), "the rest of the text and the detail");
    snprintf(want, sizeof want, "%s              policies/code-test-review.md", V);
    ASSERT(pty_row_contains(f.s, 10, want), "the reference last");
    snprintf(want, sizeof want, "%sState         Where the ticket stands", V);
    ASSERT(pty_row_contains(f.s, 12, want), "a blank line, then the next entry");
    snprintf(want, sizeof want, "%sSystem job    A job the user added", V);
    ASSERT(pty_row_contains(f.s, 14, want), "an empty title under its kind's name");
    ASSERT_CELL_ATTR(f.s, 4, 2, PTY_ATTR_BOLD);                    /* the term */
    ASSERT_CELL_ATTR(f.s, 4, 16, PTY_ATTR_BOLD);                   /* C of Code */
    ASSERT_EQ_INT(pty_cell_attr(f.s, 4, 17) & PTY_ATTR_BOLD, 0, "the other letters are not marked");
    ASSERT_CELL_ATTR(f.s, 4, 25, PTY_ATTR_BOLD);                   /* T of Test */
    ASSERT_CELL_ATTR(f.s, 4, 30, PTY_ATTR_BOLD);                   /* R of Review */
    legend_colours(&f, 6, 16);
    ASSERT_CELL_ATTR(f.s, 10, 16, PTY_ATTR_DIM);                   /* the reference */
    ASSERT_EQ_INT(pty_cell_fg(f.s, 10, 16), PTY_FG_DEFAULT, "dim in the text's colour");
    ASSERT_CELL_ATTR(f.s, 10, 43, PTY_ATTR_DIM);
    ASSERT(pty_screen_contains(f.s, "/ search"), "the keys of the document box");
    fx_close(&f);
    tui_viewdoc_free(&p);
}

static void test_description_narrow(void) {
    Fx f;
    tui_viewdoc_page p;
    draw_desc(&f, &p, 30, 60);
    const char *V = "\xE2\x94\x82";
    char want[200];
    snprintf(want, sizeof want, "%sCTR    ", V);
    ASSERT(pty_row_contains(f.s, 4, want), "the term alone on its line");
    snprintf(want, sizeof want, "%s    Code and Test Review", V);
    ASSERT(pty_row_contains(f.s, 5, want), "the expansion indented by 4");
    snprintf(want, sizeof want, "%s    \xE2\x9C\x93     reviewed", V);
    ASSERT(pty_row_contains(f.s, 7, want), "the legend, aligned");
    snprintf(want, sizeof want, "%s    It runs when the machine is idle. A review finds", V);
    ASSERT(pty_row_contains(f.s, 10, want), "the detail");
    snprintf(want, sizeof want, "%s    what the gate does not.", V);
    ASSERT(pty_row_contains(f.s, 11, want), "its wrapped line indented too");
    snprintf(want, sizeof want, "%s    policies/code-test-review.md", V);
    ASSERT(pty_row_contains(f.s, 12, want), "the reference");
    snprintf(want, sizeof want, "%s    open, in work or closed.", V);
    ASSERT(pty_row_contains(f.s, 16, want), "no wrapped line under its term");
    ASSERT_CELL_ATTR(f.s, 4, 2, PTY_ATTR_BOLD);
    legend_colours(&f, 7, 6);
    ASSERT_CELL_ATTR(f.s, 12, 6, PTY_ATTR_DIM);
    fx_close(&f);
    tui_viewdoc_free(&p);
}

static void test_check_abbrev(void) {
    char msg[200];
    ASSERT_EQ_INT(tui_viewdoc_check(&RVIEW, RCOLS, 3, msg, sizeof msg), 0, "the columns agree");
    ASSERT_EQ_INT(tui_viewdoc_check(&RVIEW, RCOLS, 2, msg, sizeof msg), 0,
                  "a column described without a title (under its kind) stands for none");
    ASSERT_EQ_INT(tui_viewdoc_check(&RVIEW, RCOLS, 1, msg, sizeof msg), -1, "a column gone");
    ASSERT_EQ_STR(msg, "description of column \"State\" has no column", "which one");
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&RVIEW, RMORE, msg, sizeof msg), 0, "every short form expanded");
    ASSERT_EQ_STR(msg, "", "and says nothing");
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&RVIEW, NULL, msg, sizeof msg), -1, "no expansion");
    ASSERT_EQ_STR(msg, "column \"CTR\" is a short form without its expansion", "which one");
    static const tui_viewdoc_col sc[] = { { "#", "x" }, { "Prio.", "y" }, { "Mixed Case", "z" } };
    tui_viewdoc v = { "x", "s", sc, 3, NULL, 0 };
    tui_viewdoc_more one[3] = { { NULL, NULL, 0, NULL, NULL, NULL } };
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, msg, sizeof msg), -1, "a symbol title");
    ASSERT_EQ_STR(msg, "column \"#\" is a short form without its expansion", "has no letter");
    one[0].expands = "Number";
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, msg, sizeof msg), -1, "a shortened word");
    ASSERT_EQ_STR(msg, "column \"Prio.\" is a short form without its expansion", "ends in a dot");
    one[1].expands = "Priority";
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, msg, sizeof msg), 0, "all expanded");
    tui_viewdoc_mark mute[] = { { "x", "", 0 } };
    one[2].marks = mute;
    one[2].nmarks = 1;
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, msg, sizeof msg), -1, "a mark without meaning");
    ASSERT_EQ_STR(msg, "mark \"x\" of column \"Mixed Case\" has no meaning", "which one");
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, NULL, 0), -1, "no message wanted");
    one[2].marks = NULL;
    one[1].expands = NULL;
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(&v, one, NULL, 0), -1, "no message wanted, a title");
    ASSERT_EQ_INT(tui_viewdoc_check_abbrev(NULL, RMORE, msg, sizeof msg), -1, "no view");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
}

static void test_check_cell(void) {
    char msg[200];
    const tui_viewdoc_more *ctr = &RMORE[0];
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, "N", msg, sizeof msg), 0, "a mark");
    ASSERT_EQ_STR(msg, "", "says nothing");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, "wait", msg, sizeof msg), 0, "a word mark");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, "\xE2\x9C\x93 N", msg, sizeof msg), 0, "two marks");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(&RMORE[1], "TUI-169  in work", msg, sizeof msg), 0,
                  "a key and words are no short forms");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(&RMORE[1], "N", msg, sizeof msg), -1, "a mark of another column");
    ASSERT_EQ_STR(msg, "\"N\" is not in the legend of its column", "which one");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(NULL, "x \xE2\x9C\x93", msg, sizeof msg), -1, "a symbol, no legend");
    ASSERT_EQ_STR(msg, "\"\xE2\x9C\x93\" is not in the legend of its column", "the symbol");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(NULL, "", msg, sizeof msg), 0, "an empty cell");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(NULL, "ABCDE", NULL, 0), 0, "a long capital word");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, "SEC", NULL, 0), -1, "no message wanted");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, "wai", NULL, 0), 0, "a small word");
    ASSERT_EQ_INT(tui_viewdoc_check_cell(ctr, NULL, msg, sizeof msg), -1, "no cell");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    tui_viewdoc_set_more(NULL, RMORE);                    /* safe */
}

static void test_memory(void) {
    tui_viewdoc_page p;
    for (int skip = 0; skip < 12; skip++) {
        fault_arm(F_CALLOC, skip, 1, ENOMEM);
        int r = tui_viewdoc_open(&p, &VIEW, COMMON, 2);
        fault_reset();
        if (r == 0) tui_viewdoc_free(&p); else ASSERT_EQ_INT(errno, ENOMEM, "ENOMEM");
        fault_arm(F_MALLOC, skip, 1, ENOMEM);
        r = tui_viewdoc_open(&p, &VIEW, COMMON, 2);
        fault_reset();
        if (r == 0) tui_viewdoc_free(&p); else ASSERT_EQ_INT(errno, ENOMEM, "ENOMEM");
    }
    ASSERT_EQ_INT(tui_viewdoc_open(&p, &VIEW, COMMON, 2), 0, "open");
    /* The description cannot be built: the page stays as it is. */
    int opened = 0;
    for (int skip = 0; skip < 8 && !opened; skip++) {
        fault_arm(F_MALLOC, skip, 1, ENOMEM);
        press(&p, 'd');
        fault_reset();
        opened = p.in_desc;
        ASSERT_EQ_INT(p.state, TUI_DIALOG_OPEN, "still open after a failed d");
    }
    tui_viewdoc_free(&p);
    /* Every allocation of the description fails once: the page stays. */
    for (fault_fn fn = F_MALLOC; fn <= F_REALLOC; fn++) {
        for (int skip = 0; skip < 60; skip++) {
            ASSERT_EQ_INT(tui_viewdoc_open(&p, &RVIEW, COMMON, 2), 0, "open");
            tui_viewdoc_set_more(&p, RMORE);
            fault_arm(fn, skip, 1, ENOMEM);
            press(&p, 'd');
            int calls = fault_calls(fn);
            fault_reset();
            ASSERT_EQ_INT(p.state, TUI_DIALOG_OPEN, "still open after a failed d");
            tui_viewdoc_free(&p);
            if (calls <= skip) break;
        }
        for (int skip = 0; skip < 60; skip++) {
            char out[64];
            fault_arm(fn, skip, 1, ENOMEM);
            int r = tui_viewdoc_markdown(&RVIEW, RMORE, out, sizeof out);
            int calls = fault_calls(fn);
            fault_reset();
            if (r < 0) ASSERT_EQ_INT(errno, ENOMEM, "the Markdown: ENOMEM");
            if (calls <= skip) break;
        }
    }
}

static const TestCase tests[] = {
    TEST_CASE(test_text),
    TEST_CASE(test_page),
    TEST_CASE(test_search_keeps_d),
    TEST_CASE(test_arguments),
    TEST_CASE(test_check),
    TEST_CASE(test_markdown),
    TEST_CASE(test_description_wide),
    TEST_CASE(test_description_narrow),
    TEST_CASE(test_check_abbrev),
    TEST_CASE(test_check_cell),
    TEST_CASE(test_memory),
};

int main(int argc, char **argv) {
    return RUN_SUITE("viewdoc", tests, 11, 60);
}
