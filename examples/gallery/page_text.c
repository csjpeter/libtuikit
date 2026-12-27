/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the pages of the text and document views (textview, sgrview, mdview, htmlrender). */

#include "gallery.h"

#include <stdio.h>
#include <string.h>

#define RENDER_WIDTH 56

/* ── textview ────────────────────────────────────────────────────────── */

typedef struct { tui_textview tv; int appended; } tx_state;

static const char *const g_tx_texts[] = {
    "A short text.",
    "A long paragraph that has to be wrapped at the width of the pane: the words are kept whole and "
    "a word wider than the line is split at the column. Wrapping is redone when the terminal is resized, "
    "and the first line shown is kept.\n\nSecond paragraph.\n\nThird paragraph.\n\nFourth.\n\nFifth.\n\n"
    "Sixth.\n\nSeventh.\n\nEighth.\n\nNinth.\n\nTenth.\n\nEleventh.\n\nTwelfth.\n\nThirteenth.\n\n"
    "Fourteenth.\n\nFifteenth.\n\nSixteenth.\n\nSeventeenth.\n\nEighteenth.\n\nNineteenth.\n\nTwentieth.",
    "",
    "Wide characters: \xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87"
    "\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\xE4\xB8\xAD\xE6\x96\x87\n"
    "Accents: \xC3\xA1\xC3\xA9\xC3\xAD\xC3\xB3\xC3\xB6\xC5\x91\xC3\xBA\xC3\xBC\xC5\xB1\n\tA tab, then text\n" };
static const char *const g_tx_names[] = { "short", "long, wrapped, scrolls", "empty", "wide, accents, tab" };
static const gal_option g_tx_opts[] = { { "text", "tui_textview_set_text", g_tx_names, 4 } };

static void tx_setup(void *st, const int *v) {
    tx_state *s = st;
    tui_textview_init(&s->tv);
    tui_textview_set_text(&s->tv, g_tx_texts[v[0]]);
}

static void tx_teardown(void *st) { tui_textview_free(&((tx_state *)st)->tv); }

static int tx_key(void *st, const tui_event *ev) {
    tx_state *s = st;
    if (gal_is_char(ev, 'a')) {
        char line[48];
        snprintf(line, sizeof line, "\nAppended line %d", ++s->appended);
        tui_textview_append(&s->tv, line, strlen(line));
    } else if (gal_is_char(ev, 'e')) tui_textview_scroll_end(&s->tv);
    else if (gal_is_char(ev, 't')) tui_textview_scroll_to(&s->tv, 5);
    else if (gal_is_char(ev, 'd')) tui_textview_scroll(&s->tv, 3);
    else return tui_textview_handle(&s->tv, ev) ? GK_USED : GK_PASS;
    return GK_USED;
}

static void tx_draw(void *st, tui_canvas c) {
    tx_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_textview_render(&s->tv, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c))),
                        gal_plain());
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "top line %d of %d, at end: %s", tui_textview_top(&s->tv),
              tui_textview_lines(&s->tv), tui_textview_at_end(&s->tv) ? "yes" : "no");
}

static const tui_statusline_hint g_tx_hints[] = {
    { "a", "append", 4 }, { "e", "end", 4 }, { "t", "to line 5", 3 }, { "d", "3 down", 3 } };

const gal_page gal_page_textview = {
    "textview", "Text and documents", "textview", "tui_textview_render",
    "Wrapped, scrolling text: lines, append, scroll to a line, to the end.",
    g_tx_opts, 1, g_tx_hints, 4, sizeof(tx_state), tx_setup, tx_teardown, tx_key, tx_draw, NULL, NULL };

/* ── sgrview ─────────────────────────────────────────────────────────── */

typedef struct { tui_sgrview sv; } sg_state;

static const char *const g_sg_texts[] = {
    "\x1b[1mbold\x1b[0m \x1b[2mdim\x1b[0m \x1b[3mitalic\x1b[0m \x1b[4munderline\x1b[0m \x1b[7mreverse\x1b[0m "
    "\x1b[9mstrike\x1b[0m\n"
    "\x1b[31mred\x1b[0m \x1b[32mgreen\x1b[0m \x1b[33myellow\x1b[0m \x1b[34mblue\x1b[0m \x1b[35mmagenta\x1b[0m "
    "\x1b[36mcyan\x1b[0m \x1b[91mbright red\x1b[0m \x1b[42;30mblack on green\x1b[0m\n"
    "\x1b[38;5;208m256-colour orange\x1b[0m \x1b[38;2;120;200;255mRGB sky blue\x1b[0m\n"
    "Line 4\nLine 5\nLine 6\nLine 7\nLine 8\nLine 9\nLine 10\nLine 11\nLine 12\nLine 13\nLine 14\nLine 15\n"
    "Line 16\nLine 17\nLine 18\nLine 19\nLine 20\n",
    "\x1b[1;36mA coloured line far longer than the pane, so that it wraps and the colour is carried over "
    "the break to the next row of the view without a reset, and then ends.\x1b[0m\nNormal again.\n"
    "Line 3\nLine 4\nLine 5\nLine 6\nLine 7\nLine 8\nLine 9\nLine 10\nLine 11\nLine 12\nLine 13\nLine 14\n"
    "Line 15\nLine 16\nLine 17\nLine 18\nLine 19\nLine 20\n",
    "Plain text with no escape sequence at all.\n" };
static const char *const g_sg_names[] = { "attributes and colours", "wrapped colour, scrolls", "plain" };
static const gal_option g_sg_opts[] = { { "text", "tui_sgrview_set_text", g_sg_names, 3 } };

static void sg_setup(void *st, const int *v) {
    sg_state *s = st;
    tui_sgrview_init(&s->sv);
    tui_sgrview_set_text(&s->sv, g_sg_texts[v[0]]);
}

static void sg_teardown(void *st) { tui_sgrview_free(&((sg_state *)st)->sv); }

static int sg_key(void *st, const tui_event *ev) {
    sg_state *s = st;
    if (gal_is_char(ev, 'e')) tui_sgrview_scroll_end(&s->sv);
    else if (gal_is_char(ev, 't')) tui_sgrview_scroll_to(&s->sv, 5);
    else if (gal_is_char(ev, 'd')) tui_sgrview_scroll(&s->sv, 3);
    else return tui_sgrview_handle(&s->sv, ev) ? GK_USED : GK_PASS;
    return GK_USED;
}

static void sg_draw(void *st, tui_canvas c) {
    sg_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_sgrview_render(&s->sv, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c))),
                       gal_plain());
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "top line %d of %d", tui_sgrview_top(&s->sv),
              tui_sgrview_lines(&s->sv));
}

static const tui_statusline_hint g_sg_hints[] = { { "e", "end", 4 }, { "t", "to line 5", 3 }, { "d", "3 down", 3 } };

const gal_page gal_page_sgrview = {
    "sgrview", "Text and documents", "sgrview", "tui_sgrview_render",
    "Text with SGR sequences: attributes, 16, 256 and RGB colours, wrapped.",
    g_sg_opts, 1, g_sg_hints, 3, sizeof(sg_state), sg_setup, sg_teardown, sg_key, sg_draw, NULL, NULL };

/* ── mdview ──────────────────────────────────────────────────────────── */

typedef struct {
    tui_mdview   mv;
    tui_sgrview  sv;     /* the output of tui_md_render, shown */
    int          shown;  /* 0: the mdview widget; 1: the sgrview of rendered text */
} md_state;

static const char *const g_md_source =
    "# Heading one\n\nA paragraph with **bold**, *italic*, `code` and a [link](https://example.org/).\n\n"
    "## Heading two\n\n- first item\n- second item\n  - nested item\n\n1. one\n2. two\n\n"
    "> A quotation that is long enough to be wrapped at the width of the view in the gallery.\n\n"
    "```\nA code block\n  keeps its lines\n```\n\n"
    "| Name | Size |\n|------|-----:|\n| a | 1 |\n| b | 22 |\n\n---\n\nThe end.\n\n"
    "Filler line 1\n\nFiller line 2\n\nFiller line 3\n\nFiller line 4\n\nFiller line 5\n";

static const char *const g_md_modes[] = { "tui_mdview", "tui_mdview plain", "tui_md_render ansi=1",
                                          "tui_md_render ansi=0", "tui_md_render_marked + strip" };
static const gal_option g_md_opts[] = { { "output", "tui_md_render", g_md_modes, 5 } };

static void md_rendered(md_state *s, int mode) {
    tui_buf b, plain;
    tui_buf_init(&b);
    tui_buf_init(&plain);
    if (mode == 2 || mode == 3) tui_md_render(g_md_source, RENDER_WIDTH, mode == 2, &b);
    else {
        tui_md_render_marked(g_md_source, RENDER_WIDTH, &b);
        tui_md_strip_marks(b.data ? b.data : "", &plain);
        tui_buf_reset(&b);
        tui_buf_append(&b, plain.data ? plain.data : "", plain.len);
    }
    tui_sgrview_init(&s->sv);
    tui_sgrview_set_text(&s->sv, b.data ? b.data : "");
    tui_buf_free(&b);
    tui_buf_free(&plain);
    s->shown = 1;
}

static void md_setup(void *st, const int *v) {
    md_state *s = st;
    tui_mdview_init(&s->mv);
    tui_mdview_set_text(&s->mv, g_md_source);
    tui_mdview_set_plain(&s->mv, v[0] == 1);
    if (v[0] >= 2) md_rendered(s, v[0]);
}

static void md_teardown(void *st) {
    md_state *s = st;
    tui_mdview_free(&s->mv);
    if (s->shown) tui_sgrview_free(&s->sv);
}

static int md_key(void *st, const tui_event *ev) {
    md_state *s = st;
    if (s->shown) return tui_sgrview_handle(&s->sv, ev) ? GK_USED : GK_PASS;
    if (gal_is_char(ev, 'e')) tui_mdview_scroll_end(&s->mv);
    else if (gal_is_char(ev, 't')) tui_mdview_scroll_to(&s->mv, 5);
    else if (gal_is_char(ev, 'd')) tui_mdview_scroll(&s->mv, 3);
    else return tui_mdview_handle(&s->mv, ev) ? GK_USED : GK_PASS;
    return GK_USED;
}

static void md_draw(void *st, tui_canvas c) {
    md_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_canvas body = tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c)));
    if (s->shown) tui_sgrview_render(&s->sv, body, gal_plain());
    else tui_mdview_render(&s->mv, body, gal_plain());
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "top line %d of %d", s->shown ? tui_sgrview_top(&s->sv) : tui_mdview_top(&s->mv),
              s->shown ? tui_sgrview_lines(&s->sv) : tui_mdview_lines(&s->mv));
}

static const tui_statusline_hint g_md_hints[] = { { "e", "end", 4 }, { "t", "to line 5", 3 }, { "d", "3 down", 3 } };

const gal_page gal_page_mdview = {
    "mdview", "Text and documents", "mdview", "tui_mdview_render",
    "Markdown: headings, emphasis, lists, quotes, code, table, links; plain mode.",
    g_md_opts, 1, g_md_hints, 3, sizeof(md_state), md_setup, md_teardown, md_key, md_draw, NULL, NULL };

/* ── htmlrender ──────────────────────────────────────────────────────── */

typedef struct { tui_sgrview sv; } ht_state;

static const char *const g_ht_samples[] = {
    "<h1>Heading</h1><p>A paragraph with <b>bold</b>, <i>italic</i>, <u>underline</u>, <s>strike</s>, "
    "<code>code</code> and <a href=\"https://example.org/\">a link</a>.</p><ul><li>one</li><li>two<ul><li>nested</li></ul>"
    "</li></ul><ol start=\"3\"><li>three</li><li>four</li></ol><blockquote>A quotation.</blockquote><hr>"
    "<pre>pre\n  formatted</pre><p style=\"color:#d33\">Coloured &amp; entities: &eacute; &#8364; &#x20AC;</p>"
    "<table><tr><th>Name</th><th>Size</th></tr><tr><td>a</td><td>1</td></tr></table>"
    "<p>Line<br>break and <img alt=\"an image\" src=\"x.png\">.</p><script>never()</script>",
    "<p>Broken <b>markup <i>mis-nested</b> text</i> &unknown; <p>unclosed" };
static const char *const g_ht_names[] = { "full subset", "broken markup" };
static const char *const g_ht_ansi[] = { "ansi=1 (styled)", "ansi=0 (plain)" };
static const gal_option g_ht_opts[] = {
    { "html", "tui_html_render", g_ht_names, 2 }, { "ansi", "tui_html_render ansi", g_ht_ansi, 2 } };

static void ht_setup(void *st, const int *v) {
    ht_state *s = st;
    tui_buf b;
    tui_buf_init(&b);
    tui_html_render(g_ht_samples[v[0]], RENDER_WIDTH, v[1] == 0, &b);
    tui_sgrview_init(&s->sv);
    tui_sgrview_set_text(&s->sv, b.data ? b.data : "");
    tui_buf_free(&b);
}

static void ht_teardown(void *st) { tui_sgrview_free(&((ht_state *)st)->sv); }

static int ht_key(void *st, const tui_event *ev) {
    return tui_sgrview_handle(&((ht_state *)st)->sv, ev) ? GK_USED : GK_PASS;
}

static void ht_draw(void *st, tui_canvas c) {
    ht_state *s = st;
    int rows = tui_canvas_rows(c);
    tui_sgrview_render(&s->sv, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 1, tui_canvas_cols(c))), gal_plain());
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "rendered at %d columns; top line %d of %d", RENDER_WIDTH,
              tui_sgrview_top(&s->sv), tui_sgrview_lines(&s->sv));
}

const gal_page gal_page_htmlrender = {
    "htmlrender", "Text and documents", "htmlrender", "tui_html_render",
    "HTML as readable terminal text: tags, lists, tables, entities, broken markup.",
    g_ht_opts, 2, NULL, 0, sizeof(ht_state), ht_setup, ht_teardown, ht_key, ht_draw, NULL, NULL };
