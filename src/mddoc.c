/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* The Markdown document box (TUI-165): title, footer of keys, search, contents, links, back. */

#include "tuikit/mddoc.h"
#include "tuikit/header.h"
#include "tuikit/statusline.h"
#include "tuikit/text.h"
#include "tuikit/viewdoc.h"
#include "edge.h"
#include "internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The box keeps a stack of documents (a followed link pushes, back pops)
 * and, for the one shown, an index of its rendering: the plain text of the
 * view's lines (the markers dropped), where each line starts, the headings
 * and the links found in it.  The index follows the width the view was last
 * drawn at, so everything that needs a line (a search, a jump to a section)
 * works on what the user sees.  A scroll that needs the new layout (back to
 * a saved line, a #section of a new file) waits for the next render.
 */

#define MDDOC_MAX_FILE (16u << 20)
#define NOTICE_MAX 200

typedef struct entry {
    char *path;              /* NULL: the text given to tui_mddoc_open() */
    char *src;
    int   top;               /* saved when a link was followed from it */
} entry;

typedef struct mdlink {
    char  *label;            /* the rendered label: the plain text of the inline */
    char  *target;
    size_t at, end;          /* in the index's plain text; end 0: not found */
} mdlink;

typedef struct painted {
    size_t a, b;             /* in the index's plain text */
    int    which;            /* in the paint list */
} painted;

typedef struct mdd {
    char          *title;
    int            dialog;
    entry         *stack;
    int            depth, cap;
    tui_mdview     mv;
    unsigned       gen;      /* counts the documents set into mv */
    /* the index */
    tui_buf        plain;
    size_t        *lstart;
    int            nl, lcap;
    unsigned       idx_gen;
    int            idx_width;
    int           *heads, *levels;
    int            nh;
    mdlink        *links;
    int            nlinks, linkcap, sel;
    /* the search */
    char           query[256];
    size_t         match;    /* where the current match starts */
    int            has_match;
    /* waits for the next render */
    int            pending_top;
    char          *pending_anchor;
    char           notice[NOTICE_MAX];
    tui_header     header;
    tui_statusline sl;
    int            modal;    /* 0 none, 1 the contents, 2 the help page */
    tui_dialog     contents;
    char         **items;
    int            nitems;   /* of the contents, fixed while it is open */
    tui_viewdoc_page help;
    /* code spans in styles of their own (tui__mddoc_paint) */
    const tui__md_paint *paint;
    int            npaint;
    painted       *spans;
    int            nspans;
} mdd;

enum { MODAL_NONE = 0, MODAL_CONTENTS, MODAL_HELP };

static const tui_statusline_hint HINTS[] = {
    { "/", "search", 6 }, { "n/N", "next", 5 }, { "o", "contents", 4 },
    { "Tab", "link", 3 }, { "Enter", "open", 2 }, { "\xE2\x86\x90", "back", 7 },
};

static const char *const KEYS[] = {
    "\xE2\x86\x91 \xE2\x86\x93 j k", "scroll a line",
    "PgUp PgDn ctrl-b ctrl-f", "scroll a page",
    "Home End g G", "the top, the end",
    "/", "search a word; n, N the next and the previous match",
    "c", "clear the search",
    "o", "the contents: jump to a section",
    "Tab Shift-Tab", "select the next, the previous link",
    "Enter", "follow the link: open the local .md file or the #section",
    "\xE2\x86\x90 Backspace q Esc", "back to the file before; close from the first",
};
static const char *const COMMON[] = { "ctrl-c", "quit", "?", "this page" };
static const tui_viewdoc VIEW = {
    "Document",
    "A Markdown document: headings, lists, tables and code shown readably, "
    "reflowed to the width. The title is on top, the keys at the bottom. Links "
    "between local .md files open the other file; back returns.",
    NULL, 0, KEYS, (int)(sizeof KEYS / sizeof KEYS[0] / 2)
};

static mdd *M(const tui_mddoc *d) { return d ? (mdd *)d->priv : NULL; }

static char *dup_n(const char *s, size_t n) {
    char *p = malloc(n + 1);
    if (!p) return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *dup_s(const char *s) { return dup_n(s ? s : "", s ? strlen(s) : 0); }

/* The notice: @p what, then @p arg when not NULL. */
static void set_notice(mdd *m, const char *what, const char *arg) {
    snprintf(m->notice, sizeof m->notice, "%s%s", what, arg ? arg : "");
}

/* ---- the links of a document ----------------------------------------- */

static void free_links(mdd *m) {
    for (int i = 0; i < m->nlinks; i++) {
        free(m->links[i].label);
        free(m->links[i].target);
    }
    free(m->links);
    m->links = NULL;
    m->nlinks = m->linkcap = 0;
    m->sel = -1;
}

static int add_link(mdd *m, const char *label, size_t ln, const char *target, size_t tn) {
    mdlink *l;
    if (m->nlinks == m->linkcap) {
        int cap = m->linkcap ? m->linkcap * 2 : 16;
        l = realloc(m->links, (size_t)cap * sizeof *l);
        if (!l) return -1;
        m->links = l;
        m->linkcap = cap;
    }
    tui_buf b;
    tui_buf_init(&b);
    char *lab = tui__md_inline_plain(label, ln, &b) == 0 ? dup_s(b.data) : NULL;
    char *tgt = dup_n(target, tn);
    tui_buf_free(&b);
    if (!lab || !tgt) {
        free(lab);
        free(tgt);
        return -1;
    }
    l = &m->links[m->nlinks++];
    memset(l, 0, sizeof *l);
    l->label = lab;
    l->target = tgt;
    return 0;
}

/* The link at @p s (a '['), written on one line as the renderer reads it:
 * the first ']' then '(' and the first ')'.  The bytes it takes, 0: none. */
static size_t link_at(mdd *m, const char *s, size_t n, int *fail) {
    const char *rb = memchr(s, ']', n);
    if (!rb || (size_t)(rb - s) + 1 >= n || rb[1] != '(') return 0;
    const char *rp = memchr(rb + 2, ')', n - (size_t)(rb + 2 - s));
    if (!rp) return 0;
    if (add_link(m, s + 1, (size_t)(rb - s) - 1, rb + 2, (size_t)(rp - rb - 2)) != 0) *fail = 1;
    return (size_t)(rp - s);
}

/* The links of one line outside a code block: escapes and code spans are skipped. */
static void line_links(mdd *m, const char *s, size_t n, int *fail) {
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\') {
            i++;
        } else if (s[i] == '`') {
            const char *e = memchr(s + i + 1, '`', n - i - 1);
            if (e) i = (size_t)(e - s);
        } else if (s[i] == '[') {
            i += link_at(m, s + i, n - i, fail);
        }
    }
}

static int is_fence(const char *s, size_t n) {
    while (n && *s == ' ') {
        s++;
        n--;
    }
    return n >= 3 && (!strncmp(s, "```", 3) || !strncmp(s, "~~~", 3));
}

static int parse_links(mdd *m, const char *src) {
    free_links(m);
    int fence = 0, fail = 0;
    for (const char *p = src; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (is_fence(p, n))
            fence = !fence;
        else if (!fence)
            line_links(m, p, n, &fail);
        p += n + (e ? 1 : 0);
    }
    return fail ? -1 : 0;
}

/* ---- the index of the rendering --------------------------------------- */

/* Whether @p pat matches the plain text at @p s: a blank in the pattern
 * stands for a run of blanks and line breaks (the rendering wrapped there). */
static size_t match_flex(const char *s, const char *pat) {
    const char *p = s;
    for (; *pat; pat++) {
        if (*pat == ' ') {
            if (*p != ' ' && *p != '\n') return 0;
            while (*p == ' ' || *p == '\n') p++;
            while (pat[1] == ' ') pat++;
        } else if (*p++ != *pat) {
            return 0;
        }
    }
    return (size_t)(p - s);
}

#define PLACE_WINDOW 512

/* Finds each link in the rendering, in order: "label (target)". */
static void place_links(mdd *m) {
    const char *t = m->plain.data ? m->plain.data : "";
    size_t from = 0;
    /* A link that is not in the rendering (its cell was cut) is looked for up
     * to the end of the text; after the budget is spent such a search looks
     * only a window ahead, so the work stays linear in the document. */
    size_t budget = 2 * m->plain.len + 4096;
    tui_buf pat;
    tui_buf_init(&pat);
    for (int i = 0; i < m->nlinks; i++) {
        mdlink *l = &m->links[i];
        tui_buf_reset(&pat);
        tui_buf_printf(&pat, "%s (%s)", l->label, l->target);
        l->at = l->end = 0;
        size_t stop = m->plain.len;
        if (budget < stop - from && stop - from > PLACE_WINDOW)
            stop = from + PLACE_WINDOW;
        size_t k = from;
        for (; pat.data && k < stop; k++) {
            size_t len = match_flex(t + k, pat.data);
            if (len) {
                l->at = k;
                l->end = from = k + len;
                break;
            }
        }
        if (l->end == 0) {
            size_t used = k - from;
            budget = used < budget ? budget - used : 0;
        }
    }
    tui_buf_free(&pat);
}

static int line_of(const mdd *m, size_t off) {
    int lo = 0, hi = m->nl - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (m->lstart[mid] <= off) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

static size_t line_len(const mdd *m, int i) {
    size_t end = i + 1 < m->nl ? m->lstart[i + 1] - 1 : m->plain.len;
    return end - m->lstart[i];
}

/* A heading's level from the line under it: = for 1, - for 2, else 3. */
static int level_of(const mdd *m, int i) {
    if (i + 1 >= m->nl || line_len(m, i + 1) == 0) return 3;
    const char *s = m->plain.data + m->lstart[i + 1];
    size_t n = line_len(m, i + 1);
    char c = s[0];
    if (c != '=' && c != '-') return 3;
    for (size_t k = 0; k < n; k++)
        if (s[k] != c) return 3;
    return c == '=' ? 1 : 2;
}

static int index_lines(mdd *m) {
    tui_mdview *mv = &m->mv;
    tui_buf_reset(&m->plain);
    m->nl = 0;
    m->nh = 0;
    if (mv->nlines > m->lcap) {
        size_t *ls = realloc(m->lstart, (size_t)mv->nlines * sizeof *ls);
        int *hs = realloc(m->heads, (size_t)mv->nlines * sizeof *hs);
        if (hs) m->heads = hs;
        if (ls) m->lstart = ls;
        int *lv = hs && ls ? realloc(m->levels, (size_t)mv->nlines * sizeof *lv) : NULL;
        if (!lv) return -1;
        m->levels = lv;
        m->lcap = mv->nlines;
    }
    for (int i = 0; i < mv->nlines; i++) {
        const char *s = mv->text.data + mv->lines[i].start;
        size_t n = mv->lines[i].len;
        m->lstart[i] = m->plain.len;
        if (n && s[0] == TUI_MD_HEAD) m->heads[m->nh++] = i;
        for (size_t k = 0; k < n; k++)
            if ((unsigned char)s[k] > 6) tui_buf_append(&m->plain, s + k, 1);
        if (i + 1 < mv->nlines) tui_buf_append(&m->plain, "\n", 1);
    }
    m->nl = mv->nlines;
    return m->plain.failed ? -1 : 0;
}

/* The code span [a, b) of the plain text is painted when its text is one
 * of the paint list's. */
static void paint_span(mdd *m, size_t a, size_t b) {
    for (int i = 0; i < m->npaint; i++) {
        if (match_flex(m->plain.data + a, m->paint[i].text) != b - a) continue;
        painted *p = realloc(m->spans, (size_t)(m->nspans + 1) * sizeof *p);
        if (!p) return;           /* drawn as any code span */
        m->spans = p;
        p[m->nspans++] = (painted){ a, b, i };
        return;
    }
}

/* Finds the code spans of the rendering in the plain text; a span that
 * wrapped goes on over the line break. */
static void place_paints(mdd *m) {
    m->nspans = 0;
    if (!m->npaint || !m->plain.data) return;
    size_t off = 0, at = 0;
    int in_code = 0;
    for (int i = 0; i < m->mv.nlines; i++) {
        const char *s = m->mv.text.data + m->mv.lines[i].start;
        for (size_t k = 0; k < m->mv.lines[i].len; k++) {
            if (s[k] == TUI_MD_CODE) {
                in_code = 1;
                at = off;
            } else if (s[k] == TUI_MD_OFF && in_code) {
                in_code = 0;
                if (off > at) paint_span(m, at, off);
            } else if ((unsigned char)s[k] > 6) {
                off++;
            }
        }
        off++;                    /* the line break */
    }
}

void tui__mddoc_paint(tui_mddoc *d, const tui__md_paint *paint, int n) {
    mdd *m = M(d);
    if (!m) return;
    m->paint = n > 0 ? paint : NULL;
    m->npaint = paint && n > 0 ? n : 0;
    m->idx_width = -1;            /* placed again at the next render */
}

static void build_index(mdd *m) {
    m->idx_gen = m->gen;
    m->idx_width = m->mv.width;
    m->has_match = 0;
    if (index_lines(m) != 0) {
        m->nl = m->nh = 0;
        tui_buf_reset(&m->plain);
        set_notice(m, "Out of memory", NULL);
        return;
    }
    for (int k = 0; k < m->nh; k++) m->levels[k] = level_of(m, m->heads[k]);
    place_links(m);
    place_paints(m);
}

/* ---- slugs, sections ------------------------------------------------- */

/* The anchor of a heading, as GitHub makes it: lower case, a blank or a '-'
 * is '-', other ASCII punctuation is dropped. */
static void slug(const char *s, size_t n, char *out, size_t size) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < size; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') out[o++] = (char)(c + 32);
        else if (c == ' ' || c == '-') out[o++] = '-';
        else if (c >= 0x80 || c == '_' || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            out[o++] = (char)c;
    }
    out[o] = '\0';
}

static int find_section(const mdd *m, const char *anchor) {
    char want[256], have[256];
    slug(anchor, strlen(anchor), want, sizeof want);
    for (int k = 0; k < m->nh; k++) {
        int i = m->heads[k];
        slug(m->plain.data + m->lstart[i], line_len(m, i), have, sizeof have);
        if (!strcmp(want, have)) return i;
    }
    return -1;
}

/* ---- the stack of documents ------------------------------------------ */

/* Shows the top entry of the stack. */
static int show_top(mdd *m) {
    entry *e = &m->stack[m->depth - 1];
    if (tui_mdview_set_text(&m->mv, e->src) != 0 || parse_links(m, e->src) != 0) return -1;
    m->gen++;
    m->has_match = 0;
    m->sel = -1;
    return 0;
}

static int push(mdd *m, char *path, char *src) {
    if (m->depth == m->cap) {
        int cap = m->cap ? m->cap * 2 : 4;
        entry *s = realloc(m->stack, (size_t)cap * sizeof *s);
        if (!s) return -1;
        m->stack = s;
        m->cap = cap;
    }
    m->stack[m->depth].path = path;
    m->stack[m->depth].src = src;
    m->stack[m->depth].top = 0;
    m->depth++;
    return 0;
}

static void drop_top(mdd *m) {
    m->depth--;
    free(m->stack[m->depth].path);
    free(m->stack[m->depth].src);
}

/* ---- the decision of a link (pure) ------------------------------------ */

/* 1 when the first @p n bytes of @p target leave the document's directory:
 * an absolute path, or a ".." among its parts. */
static int leaves_dir(const char *target, size_t n) {
    if (target[0] == '/') return 1;
    for (size_t i = 0; i < n;) {
        size_t j = i;
        while (j < n && target[j] != '/') j++;
        if (j - i == 2 && target[i] == '.' && target[i + 1] == '.') return 1;
        i = j + 1;
    }
    return 0;
}

/* The first @p n bytes of @p target (relative, inside the directory) as a
 * path from the directory of @p doc_path; NULL with errno. */
static char *resolve(const char *doc_path, const char *target, size_t n) {
    const char *slash = doc_path ? strrchr(doc_path, '/') : NULL;
    size_t dn = slash ? (size_t)(slash - doc_path) + 1 : 0;
    char *p = malloc(dn + n + 1);
    if (!p) return NULL;
    if (dn) memcpy(p, doc_path, dn);
    memcpy(p + dn, target, n);
    p[dn + n] = '\0';
    return p;
}

static int ends_md(const char *s, size_t n) {
    return n > 3 && s[n - 3] == '.' && (s[n - 2] | 32) == 'm' && (s[n - 1] | 32) == 'd';
}

/* Why the link @p target (its path @p n bytes long) does not open, or NULL. */
static const char *refusal(const char *target, size_t n) {
    if (strstr(target, "://") || !strncmp(target, "mailto:", 7)) return "Not a local file";
    if (!ends_md(target, n)) return "Not a Markdown file";
    if (leaves_dir(target, n)) return "Outside the document's directory";
    return NULL;
}

int tui__mddoc_link_action(const char *target, const char *doc_path, tui__link_action *out) {
    const char *hash = strchr(target, '#');
    size_t n = hash ? (size_t)(hash - target) : strlen(target);
    *out = (tui__link_action){ TUI__LINK_REFUSED, NULL, NULL, hash && hash[1] ? hash + 1 : NULL };
    if (target[0] == '#') {
        out->kind = TUI__LINK_SECTION;
        out->anchor = target + 1;
        return 0;
    }
    out->reason = refusal(target, n);
    if (out->reason) return 0;
    out->path = resolve(doc_path, target, n);
    if (!out->path) return -1;
    out->kind = TUI__LINK_FILE;
    return 0;
}

/* ---- following a link -------------------------------------------------- */

/* The text of the file @p path (taken over), shown on the stack with the
 * section @p anchor (NULL: none) to go to; a notice, with the cause, when
 * it cannot be read. */
static void open_file(mdd *m, char *path, const char *anchor) {
    tui_buf src;
    tui_buf_init(&src);
    char *text = NULL;
    if (tui__read_file(path, MDDOC_MAX_FILE, &src) == 0) {
        text = dup_s(src.data);
        if (!text) set_notice(m, "Out of memory", NULL);
    } else {
        snprintf(m->notice, sizeof m->notice, "Cannot open %s: %s", path, strerror(errno));
    }
    tui_buf_free(&src);
    /* The target goes with the links of this document: keep the anchor. */
    char *anch = anchor ? dup_s(anchor) : NULL;
    if (!text || (anchor && !anch)) {
        free(path);
        free(text);
        free(anch);
        return;
    }
    m->stack[m->depth - 1].top = tui_mdview_top(&m->mv);
    if (push(m, path, text) != 0) {
        free(path);
        free(text);
        free(anch);
        set_notice(m, "Out of memory", NULL);
        return;
    }
    free(m->pending_anchor);
    m->pending_anchor = anch;
    if (show_top(m) != 0) set_notice(m, "Out of memory", NULL);   /* the stack owns them now */
}

static void go_to_section(mdd *m, const char *name) {
    int line = find_section(m, name);
    if (line < 0) snprintf(m->notice, sizeof m->notice, "No section #%s", name);
    else tui_mdview_scroll_to(&m->mv, line);
}

static void follow(mdd *m) {
    if (m->sel < 0) {
        set_notice(m, "No link selected: Tab selects one", NULL);
        return;
    }
    const char *t = m->links[m->sel].target;
    tui__link_action a;
    if (tui__mddoc_link_action(t, m->stack[m->depth - 1].path, &a) != 0) {
        set_notice(m, "Out of memory", NULL);
        return;
    }
    switch (a.kind) {
    case TUI__LINK_SECTION: go_to_section(m, a.anchor); break;
    case TUI__LINK_FILE:    open_file(m, a.path, a.anchor); break;
    case TUI__LINK_REFUSED: snprintf(m->notice, sizeof m->notice, "%s: %s", a.reason, t); break;
    }
}

/* Back to the document before; from the first, the box closes. */
static void back(tui_mddoc *d, mdd *m) {
    if (m->depth <= 1) {
        d->state = TUI_DIALOG_OK;
        return;
    }
    drop_top(m);
    if (show_top(m) != 0) {
        set_notice(m, "Out of memory", NULL);
        return;
    }
    m->pending_top = m->stack[m->depth - 1].top;
}

/* ---- search ---------------------------------------------------------- */

static int ci_eq(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

/* The next match from @p from in direction @p dir, wrapping; -1 for none. */
static long find_match(const mdd *m, size_t from, int dir) {
    size_t qn = strlen(m->query), len = m->plain.len;
    if (!qn || qn > len) return -1;
    size_t span = len - qn + 1;
    for (size_t k = 0; k < span; k++) {
        size_t at = dir > 0 ? (from + k) % span : (from + span - k) % span;
        if (ci_eq(m->plain.data + at, m->query, qn)) return (long)at;
    }
    return -1;
}

/* Scrolls so that line @p line shows. */
static int shows(const mdd *m, int line);

static void reveal(mdd *m, int line) {
    if (!shows(m, line)) tui_mdview_scroll_to(&m->mv, line);
}

static void search_step(mdd *m, int dir) {
    if (!m->query[0]) {
        set_notice(m, "No search: / starts one", NULL);
        return;
    }
    size_t from;
    if (m->has_match) from = dir > 0 ? m->match + 1 : (m->match ? m->match - 1 : m->plain.len);
    else from = m->nl ? m->lstart[m->mv.top < m->nl ? m->mv.top : 0] : 0;
    long at = find_match(m, from, dir);
    if (at < 0) {
        m->has_match = 0;
        set_notice(m, "Not found: ", m->query);
        return;
    }
    m->match = (size_t)at;
    m->has_match = 1;
    reveal(m, line_of(m, m->match));
}

static void clear_search(mdd *m) {
    m->query[0] = '\0';
    m->has_match = 0;
}

static void search_accept(mdd *m) {
    snprintf(m->query, sizeof m->query, "%s", tui_statusline_prompt_text(&m->sl));
    m->has_match = 0;
    if (m->query[0]) search_step(m, 1);
}

/* ---- links: select --------------------------------------------------- */

static int link_line(const mdd *m, int i) { return line_of(m, m->links[i].at); }

static int shows(const mdd *m, int line) {
    return line >= m->mv.top && line < m->mv.top + (m->mv.rows > 0 ? m->mv.rows : 1);
}

/* Where Tab starts when the selection does not show: before the first link
 * at or below the top; Shift-Tab after the last one above the bottom. */
static int tab_start(const mdd *m, int dir) {
    int bottom = m->mv.top + (m->mv.rows > 0 ? m->mv.rows : 1);
    if (dir > 0) {
        for (int i = 0; i < m->nlinks; i++)
            if (m->links[i].end && link_line(m, i) >= m->mv.top) return i - 1;
        return -1;
    }
    for (int i = m->nlinks - 1; i >= 0; i--)
        if (m->links[i].end && link_line(m, i) < bottom) return i + 1;
    return m->nlinks;
}

/* Tab, Shift-Tab: the next, the previous link found in the rendering. */
static void select_link(mdd *m, int dir) {
    int n = m->nlinks, start = m->sel;
    if (start < 0 || !shows(m, link_line(m, start))) start = tab_start(m, dir);
    for (int k = 1; k <= n; k++) {
        int i = ((start + dir * k) % n + n) % n;
        if (m->links[i].end) {
            m->sel = i;
            reveal(m, link_line(m, i));
            return;
        }
    }
    set_notice(m, "No link in this document", NULL);
}

/* ---- the modals ------------------------------------------------------- */

static void free_items(mdd *m) {
    for (int k = 0; m->items && k < m->nitems; k++) free(m->items[k]);
    free(m->items);
    m->items = NULL;
    m->nitems = 0;
}

static void open_contents(mdd *m) {
    if (!m->nh) {
        set_notice(m, "No headings in this document", NULL);
        return;
    }
    m->items = calloc((size_t)m->nh, sizeof *m->items);
    m->nitems = m->items ? m->nh : 0;
    int fail = !m->items, cur = 0;
    for (int k = 0; !fail && k < m->nh; k++) {
        int i = m->heads[k], ind = 2 * (m->levels[k] - 1);
        size_t n = line_len(m, i);
        m->items[k] = malloc((size_t)ind + n + 1);
        if (!m->items[k]) {
            fail = 1;
            break;
        }
        memset(m->items[k], ' ', (size_t)ind);
        memcpy(m->items[k] + ind, m->plain.data + m->lstart[i], n);
        m->items[k][ind + (int)n] = '\0';
        if (i <= m->mv.top) cur = k;
    }
    if (fail || tui_dialog_menu(&m->contents, "Contents", (const char *const *)m->items, m->nh,
                                cur) != 0) {
        tui_dialog_free(&m->contents);
        free_items(m);
        set_notice(m, "Out of memory", NULL);
        return;
    }
    m->modal = MODAL_CONTENTS;
}

static void close_modal(mdd *m);

static void modal_event(mdd *m, const tui_event *ev) {
    if (m->modal == MODAL_HELP) {
        if (tui_viewdoc_handle(&m->help, ev) != TUI_DIALOG_OPEN) close_modal(m);
        return;
    }
    tui_dialog_state st = tui_dialog_handle(&m->contents, ev);
    if (st == TUI_DIALOG_OPEN) return;
    /* The headings keep their order at any width: the k-th is the k-th. */
    if (st == TUI_DIALOG_OK && m->contents.answer < m->nh)
        tui_mdview_scroll_to(&m->mv, m->heads[m->contents.answer]);
    close_modal(m);
}

/* ---- the keys --------------------------------------------------------- */

static int is_back(const tui_event *ev) {
    if (ev->type != TUI_EV_KEY || ev->mods & TUI_MOD_CTRL) return 0;
    return ev->key == TUI_KEY_LEFT || ev->key == TUI_KEY_BACKSPACE || ev->key == TUI_KEY_ESC ||
           TUI_EV_IS_CHAR(ev, 'q');
}

/* The keys of the box itself; 0 when the event is none of them. */
static int box_key(tui_mddoc *d, mdd *m, const tui_event *ev) {
    if (is_back(ev)) back(d, m);
    else if (ev->type == TUI_EV_KEY && ev->key == TUI_KEY_TAB)
        select_link(m, ev->mods & TUI_MOD_SHIFT ? -1 : 1);
    else if (ev->type == TUI_EV_KEY && ev->key == TUI_KEY_ENTER && !ev->mods) follow(m);
    else if (TUI_EV_IS_CHAR(ev, '/')) tui_statusline_begin_prompt(&m->sl, "/", NULL);
    else if (TUI_EV_IS_CHAR(ev, 'n')) search_step(m, 1);
    else if (TUI_EV_IS_CHAR(ev, 'N')) search_step(m, -1);
    else if (TUI_EV_IS_CHAR(ev, 'c')) clear_search(m);
    else if (TUI_EV_IS_CHAR(ev, 'o')) open_contents(m);
    else if (TUI_EV_IS_CHAR(ev, '?')) m->modal = tui_viewdoc_open(&m->help, &VIEW, COMMON, 2) == 0
                                                     ? MODAL_HELP : MODAL_NONE;
    else return 0;
    return 1;
}

tui_dialog_state tui_mddoc_handle(tui_mddoc *d, const tui_event *ev) {
    mdd *m = M(d);
    if (!m || !ev) return TUI_DIALOG_CANCELLED;
    if (d->state != TUI_DIALOG_OPEN) return d->state;
    if (TUI_EV_IS_CTRL(ev, 'c')) {
        d->state = TUI_DIALOG_CANCELLED;      /* quits at once, from anywhere */
        return d->state;
    }
    if (ev->type == TUI_EV_KEY || ev->type == TUI_EV_PASTE) m->notice[0] = '\0';
    if (m->modal) {
        modal_event(m, ev);
    } else if (tui_statusline_prompt_active(&m->sl)) {
        if (tui_statusline_handle(&m->sl, ev) == TUI_STATUSLINE_ACCEPT) search_accept(m);
    } else if (!tui_mdview_handle(&m->mv, ev)) {
        box_key(d, m, ev);
    }
    return d->state;
}

/* ---- drawing ---------------------------------------------------------- */

/* A range [a, b) of the index's plain text. */
typedef struct span {
    size_t a, b;
} span;

/* Draws the plain range @p r again in @p st where it shows in @p body. */
static void overlay(const mdd *m, tui_canvas body, span sp, tui_style st) {
    size_t a = sp.a, b = sp.b;
    int rows = tui_canvas_rows(body);
    for (int r = 0; r < rows && m->mv.top + r < m->nl; r++) {
        int i = m->mv.top + r;
        size_t ls = m->lstart[i], le = ls + line_len(m, i);
        size_t x = a > ls ? a : ls, y = b < le ? b : le;
        if (x >= y) continue;
        char *part = dup_n(m->plain.data + x, y - x);
        if (!part) return;
        tui_canvas_put(body, r, tui_strn_width(m->plain.data + ls, x - ls), part, st);
        free(part);
    }
}

static void highlight(const mdd *m, tui_canvas body) {
    tui_style hl = tui_scheme_style(TUI_ROLE_TEXT);
    hl.fg = TUI_STYLE_ACCENT.fg;
    hl.attrs |= TUI_ATTR_BOLD | TUI_ATTR_UNDERLINE;
    size_t qn = strlen(m->query);
    if (qn && m->nl) {
        size_t from = m->lstart[m->mv.top], to = m->plain.len;
        if (m->mv.top + tui_canvas_rows(body) < m->nl) to = m->lstart[m->mv.top + tui_canvas_rows(body)];
        for (size_t k = from; k + qn <= to; k++)
            if (ci_eq(m->plain.data + k, m->query, qn)) {
                span sp = { k, k + qn };
                overlay(m, body, sp, m->has_match && k == m->match ? TUI_STYLE_SELECTION : hl);
                k += qn - 1;
            }
    }
    if (m->sel >= 0 && m->links[m->sel].end)
        overlay(m, body, (span){ m->links[m->sel].at, m->links[m->sel].end }, TUI_STYLE_SELECTION);
}

/* Applies what waited for the layout; 1 when the view scrolled. */
static int apply_pending(mdd *m) {
    int moved = 0;
    if (m->pending_top >= 0) {
        tui_mdview_scroll_to(&m->mv, m->pending_top);
        m->pending_top = -1;
        moved = 1;
    }
    if (m->pending_anchor) {
        int line = find_section(m, m->pending_anchor);
        if (line < 0) set_notice(m, "No section #", m->pending_anchor);
        else tui_mdview_scroll_to(&m->mv, line);
        free(m->pending_anchor);
        m->pending_anchor = NULL;
        moved = line >= 0;
    }
    return moved;
}

/* The painted code spans, over the view's drawing. */
static void paint(const mdd *m, tui_canvas body, tui_style text) {
    if (m->mv.plain) return;
    for (int i = 0; i < m->nspans; i++) {
        const tui__md_paint *p = &m->paint[m->spans[i].which];
        tui_style rs = tui_scheme_style((tui_role)p->role);
        tui_style st = text;
        st.fg = rs.fg;
        st.attrs = (uint16_t)(rs.attrs | p->attrs);
        overlay(m, body, (span){ m->spans[i].a, m->spans[i].b }, st);
    }
}

static void draw_body(mdd *m, tui_canvas body) {
    tui_style text = tui_scheme_style(TUI_ROLE_TEXT);
    tui_mdview_render(&m->mv, body, text);
    if (m->idx_gen != m->gen || m->idx_width != m->mv.width) build_index(m);
    if (apply_pending(m)) tui_mdview_render(&m->mv, body, text);
    paint(m, body, text);
    highlight(m, body);
}

/* The label of the box: its title, and the file shown after a link. */
static void label(const mdd *m, char *out, size_t size) {
    const char *p = m->stack[m->depth - 1].path;
    const char *base = p && strrchr(p, '/') ? strrchr(p, '/') + 1 : p;
    if (m->depth > 1) snprintf(out, size, "%s \xC2\xB7 %s", m->title, base);
    else snprintf(out, size, "%s", m->title);
}

static void draw_footer(mdd *m, tui_canvas c, int row) {
    tui_statusline_set_position_index(&m->sl, m->mv.top + 1, m->mv.nlines);
    tui_statusline_render(&m->sl, tui_canvas_sub(c, tui_rect_make(row, 0, 1, tui_canvas_cols(c))));
}

static void render_full(mdd *m, tui_canvas c, const char *lab) {
    int rows = tui_canvas_rows(c), cols = tui_canvas_cols(c);
    tui_canvas body = tui_canvas_sub(c, tui_rect_make(1, 0, rows - 2, cols));
    draw_body(m, body);
    tui_header_set_left(&m->header, lab);
    tui_header_set_notice(&m->header, m->notice, TUI_STYLE_ERROR);
    tui_header_render(&m->header, c);
    draw_footer(m, c, rows - 1);
}

static void render_dialog(mdd *m, tui_canvas c, const char *lab) {
    int rows = tui_canvas_rows(c), cols = tui_canvas_cols(c);
    tui_rect box = tui_rect_inset(tui_rect_make(0, 0, rows, cols), 1);
    tui_style frame = tui_scheme_style(TUI_ROLE_FRAME);
    tui_canvas_fill(c, box, tui_scheme_style(TUI_ROLE_TEXT));
    tui_canvas_box(c, box, lab, frame);
    tui_canvas in = tui_canvas_sub(c, tui_rect_inset(box, 1));
    int ir = tui_canvas_rows(in);
    draw_body(m, tui_canvas_sub(in, tui_rect_make(0, 0, ir - 1, tui_canvas_cols(in))));
    draw_footer(m, in, ir - 1);
    if (m->notice[0])
        tui_canvas_put(c, box.row + box.rows - 1, box.col + 2, m->notice, TUI_STYLE_ERROR);
}

void tui_mddoc_render(tui_mddoc *d, tui_canvas c) {
    mdd *m = M(d);
    if (!m || tui_canvas_rows(c) < (m->dialog ? 5 : 3) || tui_canvas_cols(c) < 4) return;
    char lab[300];
    label(m, lab, sizeof lab);
    if (m->dialog) render_dialog(m, c, lab);
    else render_full(m, c, lab);
    if (m->modal == MODAL_HELP) tui_viewdoc_render(&m->help, c);
    else if (m->modal == MODAL_CONTENTS) tui_dialog_render(&m->contents, c);
}

/* ---- life ------------------------------------------------------------- */

static int start(tui_mddoc *d, const char *title, const char *path, char *src) {
    mdd *m = calloc(1, sizeof *m);
    char *p = path ? dup_s(path) : NULL;
    d->priv = m;
    if (m) {
        m->sel = -1;
        m->pending_top = -1;
        tui_mdview_init(&m->mv);
        tui_buf_init(&m->plain);
        tui_header_init(&m->header);
        tui_statusline_init(&m->sl);
        tui_statusline_set_hints(&m->sl, HINTS, (int)(sizeof HINTS / sizeof HINTS[0]));
        m->title = dup_s(title);
    }
    if (!m || !m->title || !src || (path && !p) || push(m, p, src) != 0) {
        free(p);
        free(src);
        tui_mddoc_free(d);
        errno = ENOMEM;
        return -1;
    }
    if (show_top(m) != 0) {          /* the stack owns the path and the text now */
        tui_mddoc_free(d);
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

int tui_mddoc_open(tui_mddoc *d, const char *title, const char *md) {
    if (!d) {
        errno = EINVAL;
        return -1;
    }
    memset(d, 0, sizeof *d);
    return start(d, title, NULL, dup_s(md));
}

int tui_mddoc_open_file(tui_mddoc *d, const char *title, const char *path) {
    if (!d || !path || !path[0]) {
        errno = EINVAL;
        return -1;
    }
    memset(d, 0, sizeof *d);
    tui_buf b;
    tui_buf_init(&b);
    if (tui__read_file(path, MDDOC_MAX_FILE, &b) != 0) {
        int err = errno;
        tui_buf_free(&b);
        errno = err;
        return -1;
    }
    char *src = dup_s(b.data);
    tui_buf_free(&b);
    const char *base = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    return start(d, title ? title : base, path, src);
}

void tui_mddoc_set_dialog(tui_mddoc *d, int dialog) {
    mdd *m = M(d);
    if (m) m->dialog = dialog != 0;
}

const char *tui_mddoc_path(const tui_mddoc *d) {
    mdd *m = M(d);
    return m ? m->stack[m->depth - 1].path : NULL;
}

tui_mdview *tui_mddoc_view(tui_mddoc *d) {
    mdd *m = M(d);
    return m ? &m->mv : NULL;
}

const char *tui_mddoc_notice(const tui_mddoc *d) {
    mdd *m = M(d);
    return m ? m->notice : "";
}

static void close_modal(mdd *m) {
    if (m->modal == MODAL_HELP) tui_viewdoc_free(&m->help);
    if (m->modal == MODAL_CONTENTS) {
        tui_dialog_free(&m->contents);
        free_items(m);
    }
    m->modal = MODAL_NONE;
}

void tui_mddoc_free(tui_mddoc *d) {
    mdd *m = M(d);
    if (!m) {
        if (d) memset(d, 0, sizeof *d);
        return;
    }
    close_modal(m);
    while (m->depth) drop_top(m);
    free(m->stack);
    free(m->title);
    tui_mdview_free(&m->mv);
    tui_buf_free(&m->plain);
    free(m->lstart);
    free(m->heads);
    free(m->levels);
    free_links(m);
    free(m->spans);
    free(m->pending_anchor);
    tui_statusline_free(&m->sl);
    free(m);
    memset(d, 0, sizeof *d);
}
