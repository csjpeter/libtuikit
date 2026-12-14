/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-21 */
/* The help page and the view description: a view registers once, every program gets the rule. */

#include "tuikit/viewdoc.h"
#include "tuikit/mddoc.h"
#include "tuikit/text.h"
#include "internal.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REMINDER "Press d: what this view is and what each column means."

static const char *nz(const char *s) { return s ? s : ""; }

static int valid(const tui_viewdoc *v) {
    return v && (v->ncols == 0 || v->cols) && v->ncols >= 0 && (v->nkeys == 0 || v->keys) &&
           v->nkeys >= 0;
}

int tui_viewdoc_text(const tui_viewdoc *v, char *out, size_t size) {
    if (!valid(v) || (!out && size > 0)) {
        errno = EINVAL;
        return -1;
    }
    int w = 0;
    for (int i = 0; i < v->ncols; i++) {
        int tw = tui_str_width(nz(v->cols[i].title));
        if (tw > w) w = tw;
    }
    size_t need = 0;
    char *o = out;
    size_t left = size;
#define PUT(...) do { \
        int n_ = snprintf(o, left, __VA_ARGS__); \
        need += (size_t)n_; \
        size_t adv_ = (size_t)n_ < left ? (size_t)n_ : (left ? left - 1 : 0); \
        if (o) o += adv_; \
        left -= adv_; \
    } while (0)
    PUT("%s", nz(v->statement));
    if (v->ncols > 0) PUT("\n");
    for (int i = 0; i < v->ncols; i++) {
        const char *t = nz(v->cols[i].title);
        PUT("\n%s%*s  %s", t, w - tui_str_width(t), "", nz(v->cols[i].text));
    }
#undef PUT
    return (int)need;
}

/* ---- the description as Markdown (TUI-169) ----------------------------- */

/* The private parts of the page: reserved[0] the optional column parts,
 * reserved[1] the open description. */
typedef struct vd_desc {
    tui_mddoc      doc;
    tui__md_paint *paint;
    int            npaint;
} vd_desc;

/* The marks and the references, painted in the description. */
typedef struct paints {
    tui__md_paint *p;
    int            n;
    int            failed;
} paints;

/* How a code span is painted. */
typedef struct paint_as {
    int      role;
    uint16_t attrs;
} paint_as;

static int ascii_alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

static int is_break(char c) { return c == '\n' || c == '\r' || c == '\t'; }

/* The block syntax at the start of a line defused: a backslash before a
 * '#', '>', '|', '-', '+' or ':', and before the '.' of "12.". */
static size_t esc_start(tui_buf *b, const char *s, size_t n) {
    size_t k = 0;
    if (n && strchr("#>|-+:", s[0])) tui_buf_puts(b, "\\");
    while (k < n && s[k] >= '0' && s[k] <= '9') tui_buf_append(b, s + k++, 1);
    if (k && k < n && s[k] == '.') tui_buf_puts(b, "\\");
    return k;
}

/* Appends the @p n bytes of @p s with the inline Markdown characters
 * escaped, a line break a blank; with @p start the block syntax at its
 * start defused too. */
static void esc_n(tui_buf *b, const char *s, size_t n, int start) {
    for (size_t k = start ? esc_start(b, s, n) : 0; k < n; k++) {
        if (strchr("\\`*_[]", s[k])) tui_buf_puts(b, "\\");
        tui_buf_append(b, is_break(s[k]) ? " " : s + k, 1);
    }
}

static void esc(tui_buf *b, const char *s, int start) { esc_n(b, s, strcspn(s, ""), start); }

/* Remembers the code span text @p t (taken over) for paint. */
static void remember(paints *pl, tui_buf *t, paint_as how) {
    tui__md_paint *np = t->failed ? NULL : realloc(pl->p, (size_t)(pl->n + 1) * sizeof *np);
    if (!np) {
        tui_buf_free(t);
        pl->failed = 1;
        return;
    }
    pl->p = np;
    pl->p[pl->n++] = (tui__md_paint){ t->data, how.role, how.attrs };
}

/* A code span of @p s (its backticks made quotes), remembered for paint. */
static void put_code(tui_buf *b, const char *s, paint_as how, paints *pl) {
    tui_buf t;
    tui_buf_init(&t);
    for (const char *c = s; *c; c++)
        tui_buf_append(&t, *c == '`' ? "'" : is_break(*c) ? " " : c, 1);
    tui_buf_puts(b, "`");
    tui_buf_append(b, t.data ? t.data : "", t.len);
    tui_buf_puts(b, "`");
    if (pl && t.len) remember(pl, &t, how);       /* the paint list owns the text now */
    else tui_buf_free(&t);
}

/* Marks in @p mark the letters of @p words that make the short form @p abbr:
 * each letter of it goes on in the same word or starts a later one.
 * 0 when a letter is not found (nothing is marked then). */
static int letters_of(const char *abbr, const char *words, char *mark) {
    long prev = -1;
    for (const char *a = abbr; *a; a++) {
        if (!ascii_alnum(*a)) continue;
        long k = prev + 1;
        int same = prev >= 0 && ascii_alnum(words[k]) && lower(words[k]) == lower(*a);
        while (!same && words[k] &&
               !(lower(words[k]) == lower(*a) && (k == 0 || !ascii_alnum(words[k - 1]))))
            k++;
        if (!words[k]) return 0;
        mark[k] = 1;
        prev = k;
    }
    return prev >= 0;
}

/* The expansion, the letters of the title in bold. */
static void expansion(tui_buf *b, const char *title, const char *words) {
    size_t n = strcspn(words, "");
    char *mark = calloc(n + 1, 1);
    if (!mark || !letters_of(title, words, mark)) {
        esc(b, words, 0);
        free(mark);
        return;
    }
    for (size_t k = 0; k < n; k++) {
        if (mark[k] && (k == 0 || !mark[k - 1])) tui_buf_puts(b, "**");
        esc_n(b, words + k, 1, 0);
        if (mark[k] && !mark[k + 1]) tui_buf_puts(b, "**");
    }
    free(mark);
}

/* The length of the first sentence of @p s: up to a '.', '!' or '?' that a
 * blank and a capital letter follow; the whole text when there is none. */
static size_t summary_len(const char *s) {
    size_t k = 0;
    for (; s[k]; k++) {
        if (!strchr(".!?", s[k]) || s[k + 1] != ' ') continue;
        size_t j = k + 1;
        while (s[j] == ' ') j++;
        if (s[j] >= 'A' && s[j] <= 'Z') return k + 1;
    }
    return k;
}

/* The text after the summary and the detail: one paragraph. */
static void rest_and_detail(tui_buf *b, const char *rest, const char *detail) {
    while (*rest == ' ') rest++;
    if (!*rest && !(detail && *detail)) return;
    tui_buf_puts(b, ": ");
    esc(b, rest, 0);
    if (*rest && detail && *detail) tui_buf_puts(b, " ");
    if (detail) esc(b, detail, 0);
    tui_buf_puts(b, "\n");
}

static void legend(tui_buf *b, const tui_viewdoc_more *mo, paints *pl) {
    for (int k = 0; mo && mo->marks && k < mo->nmarks; k++) {
        tui_buf_puts(b, ": ");
        put_code(b, nz(mo->marks[k].mark), (paint_as){ mo->marks[k].role, 0 }, pl);
        tui_buf_puts(b, " ");
        esc(b, nz(mo->marks[k].meaning), 0);
        tui_buf_puts(b, "\n");
    }
}

/* The term of a column: its title, or its kind's name. */
static const char *term_of(const tui_viewdoc_col *c, const tui_viewdoc_more *mo) {
    if (c->title && c->title[0]) return c->title;
    return mo && mo->kind && mo->kind[0] ? mo->kind : "(untitled)";
}

/* One column: its term, then its definition lines. */
static void column(tui_buf *b, const tui_viewdoc_col *c, const tui_viewdoc_more *mo, paints *pl) {
    tui_buf_puts(b, "\n\n");
    esc(b, term_of(c, mo), 1);
    tui_buf_puts(b, "\n");
    if (mo && mo->expands && *mo->expands) {
        tui_buf_puts(b, ": ");
        expansion(b, nz(c->title), mo->expands);
        tui_buf_puts(b, "\n");
    }
    const char *text = nz(c->text);
    size_t sn = summary_len(text);
    if (sn) {
        tui_buf_puts(b, ": ");
        esc_n(b, text, sn, 0);
        tui_buf_puts(b, "\n");
    }
    legend(b, mo, pl);
    rest_and_detail(b, text + sn, mo ? mo->detail : NULL);
    if (mo && mo->ref && *mo->ref) {
        tui_buf_puts(b, ": ");
        put_code(b, mo->ref, (paint_as){ TUI_ROLE_TEXT, TUI_ATTR_DIM }, pl);
        tui_buf_puts(b, "\n");
    }
}

/* The statement, each of its lines defused, without its leading blanks. */
static void statement(tui_buf *b, const char *st) {
    for (const char *line = st; *line;) {
        size_t n = strcspn(line, "\n");
        size_t ind = 0;
        while (ind < n && line[ind] == ' ') ind++;
        esc_n(b, line + ind, n - ind, 1);
        if (line[n]) tui_buf_puts(b, "\n");
        line += n + (line[n] ? 1 : 0);
    }
}

static void build_md(const tui_viewdoc *v, const tui_viewdoc_more *more, tui_buf *b, paints *pl) {
    statement(b, nz(v->statement));
    for (int i = 0; i < v->ncols; i++) column(b, &v->cols[i], more ? &more[i] : NULL, pl);
}

int tui_viewdoc_markdown(const tui_viewdoc *v, const tui_viewdoc_more *more, char *out,
                         size_t size) {
    if (!valid(v) || (!out && size > 0)) {
        errno = EINVAL;
        return -1;
    }
    tui_buf b;
    tui_buf_init(&b);
    build_md(v, more, &b, NULL);
    if (b.failed || b.len > INT_MAX) {
        tui_buf_free(&b);
        errno = ENOMEM;
        return -1;
    }
    if (size) snprintf(out, size, "%s", b.data ? b.data : "");
    int n = (int)b.len;
    tui_buf_free(&b);
    return n;
}

/* ---- the page ------------------------------------------------------------ */

static const tui_viewdoc_more *more_of(const tui_viewdoc_page *p) {
    return (const tui_viewdoc_more *)p->reserved[0];
}

static vd_desc *desc_of(const tui_viewdoc_page *p) { return (vd_desc *)p->reserved[1]; }

int tui_viewdoc_open(tui_viewdoc_page *p, const tui_viewdoc *v, const char *const *common,
                     int ncommon) {
    if (!p || !valid(v) || ncommon < 0 || (ncommon > 0 && !common)) {
        errno = EINVAL;
        return -1;
    }
    memset(p, 0, sizeof *p);
    p->view = v;
    p->state = TUI_DIALOG_OPEN;
    /* "This view" and "Every view" head the two groups. */
    int n = 2 + v->nkeys + ncommon;
    p->pairs = calloc((size_t)n * 2, sizeof *p->pairs);
    if (!p->pairs) {
        errno = ENOMEM;
        return -1;
    }
    int k = 0;
    p->pairs[k++] = "This view";
    p->pairs[k++] = "";
    for (int i = 0; i < 2 * v->nkeys; i++) p->pairs[k++] = v->keys[i];
    p->pairs[k++] = "Every view";
    p->pairs[k++] = "";
    for (int i = 0; i < 2 * ncommon; i++) p->pairs[k++] = common[i];
    char title[96];
    snprintf(title, sizeof title, "%s help", nz(v->name));
    if (tui_dialog_help(&p->help, title, p->pairs, n) != 0 ||
        tui__dialog_help_text(&p->help, REMINDER) != 0) {
        tui_viewdoc_free(p);
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

void tui_viewdoc_set_more(tui_viewdoc_page *p, const tui_viewdoc_more *more) {
    if (p) p->reserved[0] = (void *)(uintptr_t)more;
}

static void free_desc(vd_desc *d) {
    if (!d) return;
    tui_mddoc_free(&d->doc);
    for (int i = 0; i < d->npaint; i++) free((char *)(uintptr_t)d->paint[i].text);
    free(d->paint);
    free(d);
}

/* The description opens in a document box of its own. */
static int open_desc(tui_viewdoc_page *p) {
    vd_desc *d = calloc(1, sizeof *d);
    if (!d) return -1;
    paints pl = { NULL, 0, 0 };
    tui_buf b;
    tui_buf_init(&b);
    build_md(p->view, more_of(p), &b, &pl);
    d->paint = pl.p;
    d->npaint = pl.n;
    char title[96];
    snprintf(title, sizeof title, "%s view", nz(p->view->name));
    int r = b.failed || pl.failed ? -1 : tui_mddoc_open(&d->doc, title, b.data ? b.data : "");
    tui_buf_free(&b);
    if (r != 0) {
        free_desc(d);
        return -1;
    }
    tui_mddoc_set_dialog(&d->doc, 1);
    tui__mddoc_paint(&d->doc, d->paint, d->npaint);
    p->reserved[1] = d;
    p->in_desc = 1;
    return 0;
}

tui_dialog_state tui_viewdoc_handle(tui_viewdoc_page *p, const tui_event *ev) {
    if (!p || !ev) return TUI_DIALOG_CANCELLED;
    if (p->state != TUI_DIALOG_OPEN) return p->state;
    if (p->in_desc) {
        if (tui_mddoc_handle(&desc_of(p)->doc, ev) != TUI_DIALOG_OPEN) p->state = TUI_DIALOG_OK;
        return p->state;
    }
    /* answer is 1 while the search line of the page has the keyboard: a d is then text. */
    if (TUI_EV_IS_CHAR(ev, 'd') && p->help.answer != 1) {
        open_desc(p);   /* on failure the page stays as it is */
        return p->state;
    }
    if (tui_dialog_handle(&p->help, ev) != TUI_DIALOG_OPEN) p->state = TUI_DIALOG_OK;
    return p->state;
}

void tui_viewdoc_render(tui_viewdoc_page *p, tui_canvas c) {
    if (!p) return;
    if (p->in_desc) tui_mddoc_render(&desc_of(p)->doc, c);
    else tui_dialog_render(&p->help, c);
}

void tui_viewdoc_free(tui_viewdoc_page *p) {
    if (!p) return;
    tui_dialog_free(&p->help);
    tui_dialog_free(&p->desc);
    free_desc(desc_of(p));
    free(p->pairs);
    memset(p, 0, sizeof *p);
}

/* The first registered column from @p j on that has a title: one without
 * (described under its kind's name) stands for a column without a title. */
static int next_titled(const tui_viewdoc *v, int j) {
    while (j < v->ncols && !nz(v->cols[j].title)[0]) j++;
    return j;
}

int tui_viewdoc_check(const tui_viewdoc *v, const tui_table_col *cols, int ncols, char *msg,
                      size_t size) {
    if (!valid(v) || ncols < 0 || (ncols > 0 && !cols)) {
        errno = EINVAL;
        return -1;
    }
    if (msg && size) msg[0] = '\0';
    int j = next_titled(v, 0);
    for (int i = 0; i < ncols; i++) {
        if (!cols[i].title || !cols[i].title[0]) continue;
        if (j >= v->ncols) {
            if (msg) snprintf(msg, size, "column \"%s\" is not described", cols[i].title);
            return -1;
        }
        if (strcmp(cols[i].title, nz(v->cols[j].title)) != 0) {
            if (msg)
                snprintf(msg, size, "column \"%s\" is described as \"%s\"", cols[i].title,
                         nz(v->cols[j].title));
            return -1;
        }
        j = next_titled(v, j + 1);
    }
    if (j < v->ncols) {
        if (msg) snprintf(msg, size, "description of column \"%s\" has no column", nz(v->cols[j].title));
        return -1;
    }
    return 0;
}

/* ---- abbreviations (TUI-169) --------------------------------------------- */

/* A short form: no small letter (all capitals, or no letter at all), or a
 * word that ends in '.' after a letter ("Prio."). */
static int short_form(const char *s) {
    int small = 0;
    for (const char *t = s; *t; t++) {
        if (*t >= 'a' && *t <= 'z') small = 1;
        if (*t == '.' && t > s && ascii_alnum(t[-1]) && (t[1] == ' ' || !t[1])) return 1;
    }
    return *s && !small;
}

static int has_text(const char *s) { return s && *s; }

int tui_viewdoc_check_abbrev(const tui_viewdoc *v, const tui_viewdoc_more *more, char *msg,
                             size_t size) {
    if (!valid(v)) {
        errno = EINVAL;
        return -1;
    }
    if (msg && size) msg[0] = '\0';
    for (int i = 0; i < v->ncols; i++) {
        const char *t = nz(v->cols[i].title);
        const tui_viewdoc_more *mo = more ? &more[i] : NULL;
        if (*t && short_form(t) && !(mo && has_text(mo->expands))) {
            if (msg) snprintf(msg, size, "column \"%s\" is a short form without its expansion", t);
            return -1;
        }
        for (int k = 0; mo && mo->marks && k < mo->nmarks; k++) {
            if (has_text(mo->marks[k].meaning)) continue;
            if (msg)
                snprintf(msg, size, "mark \"%s\" of column \"%s\" has no meaning",
                         nz(mo->marks[k].mark), t);
            return -1;
        }
    }
    return 0;
}

/* A word of a cell that needs explaining: no small letter, no digit, at
 * most 4 cells. */
static int short_word(const char *w, size_t n) {
    for (size_t k = 0; k < n; k++)
        if ((w[k] >= 'a' && w[k] <= 'z') || (w[k] >= '0' && w[k] <= '9')) return 0;
    return n && tui_strn_width(w, n) <= 4;
}

/* The @p n bytes at @p w are a mark of the column. */
static int is_mark(const tui_viewdoc_more *mo, const char *w, size_t n) {
    for (int k = 0; mo && mo->marks && k < mo->nmarks; k++) {
        const char *m = nz(mo->marks[k].mark);
        if (!strncmp(m, w, n) && !m[n]) return 1;
    }
    return 0;
}

int tui_viewdoc_check_cell(const tui_viewdoc_more *col, const char *cell, char *msg, size_t size) {
    if (!cell) {
        errno = EINVAL;
        return -1;
    }
    if (msg && size) msg[0] = '\0';
    if (is_mark(col, cell, strcspn(cell, ""))) return 0;
    for (const char *t = cell; *t;) {
        t += strspn(t, " ");
        size_t n = strcspn(t, " ");
        if (short_word(t, n) && !is_mark(col, t, n)) {
            if (msg) snprintf(msg, size, "\"%.*s\" is not in the legend of its column", (int)n, t);
            return -1;
        }
        t += n;
    }
    return 0;
}
