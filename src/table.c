/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-13 */
/* The table: columns, a header and a selection the widget owns. */

#include "tuikit/table.h"
#include "tuikit/text.h"
#include "internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CELL_TEXT  1024
#define CELL_SPANS 24
#define ROW_TEXT   256
#define GUTTER     2

struct tui_table_cell {
    char      text[CELL_TEXT];
    size_t    len;
    int       nspan;
    int       prefix_spans;   /* the first spans that are never cut */
    int       body_started;
    struct {
        uint16_t  off, end;
        tui_style st;
    } span[CELL_SPANS];
};

struct tui_table_row {
    tui_row_kind kind;
    tui_style    style;
    char         mark[5];
    tui_style    mark_style;
    char         text[ROW_TEXT];
    int          span_first, span_n;   /* a spanned cell: columns first .. first+n-1; n < 2: none */
};

/* ── The model's side: cells and rows ──────────────────────────────── */

/* The bytes of @p s that fit in @p cap bytes without splitting a UTF-8
 * sequence. */
static size_t utf8_prefix(const char *s, size_t cap) {
    size_t n = strlen(s);
    if (n <= cap) return n;
    n = cap;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    return n;
}

static void cell_append(tui_table_cell *c, const char *s, tui_style st, int prefix) {
    if (!s || !*s || c->nspan >= CELL_SPANS) return;
    size_t n = utf8_prefix(s, CELL_TEXT - 1 - c->len);
    if (n == 0) return;
    memcpy(c->text + c->len, s, n);
    c->span[c->nspan].off = (uint16_t)c->len;
    c->span[c->nspan].end = (uint16_t)(c->len + n);
    c->span[c->nspan].st = st;
    c->nspan++;
    c->len += n;
    c->text[c->len] = '\0';
    if (prefix && !c->body_started) c->prefix_spans = c->nspan;
    else c->body_started = 1;
}

void tui_table_cell_prefix(tui_table_cell *c, const char *utf8, tui_style st) {
    if (c) cell_append(c, utf8, st, 1);
}

void tui_table_cell_put(tui_table_cell *c, const char *utf8, tui_style st) {
    if (c) cell_append(c, utf8, st, 0);
}

void tui_table_row_kind(tui_table_row *r, tui_row_kind kind) {
    if (r) r->kind = kind;
}

void tui_table_row_style(tui_table_row *r, tui_style st) {
    if (r) r->style = st;
}

void tui_table_row_mark(tui_table_row *r, const char *glyph, tui_style st) {
    if (!r || !glyph || !*glyph) return;
    int k = tui_utf8_seq_len((unsigned char)glyph[0]);
    size_t n = strlen(glyph);
    if (k < 1 || (size_t)k > n) k = 1;
    memcpy(r->mark, glyph, (size_t)k);
    r->mark[k] = '\0';
    r->mark_style = st;
}

void tui_table_row_text(tui_table_row *r, const char *text) {
    if (!r) return;
    r->text[0] = '\0';
    if (!text) return;
    size_t n = utf8_prefix(text, ROW_TEXT - 1);
    memcpy(r->text, text, n);
    r->text[n] = '\0';
}

void tui_table_row_span(tui_table_row *r, int first, int ncols) {
    if (!r) return;
    if (first < 0 || ncols < 2) {
        r->span_first = 0;
        r->span_n = 0;
        return;
    }
    r->span_first = first;
    r->span_n = ncols;
}

/* What column @p i is in the row's span: 0 outside it (or a data row without
 * one), 1 the first shown column of it (@p *w is the width of the whole
 * cell: the shown columns and the blanks between them), 2 another column
 * of it (drawn as part of the first). */
static int span_state(const tui_table_row *r, const int *widths, int i, int *w) {
    if (r->span_n < 2 || i < r->span_first || i >= r->span_first + r->span_n) return 0;
    int shown = 0, sum = 0;
    for (int k = r->span_first; k < r->span_first + r->span_n && k < 64; k++) {
        if (widths[k] == 0) continue;
        if (shown == 0 && k != i) return 2;   /* an earlier shown column leads */
        shown++;
        sum += widths[k];
    }
    if (shown == 0) return 0;
    *w = sum + shown - 1;
    return 1;
}

static void row_describe(const tui_table *t, int index, tui_table_row *r) {
    memset(r, 0, sizeof(*r));
    if (t->model.row) t->model.row(t->model.ctx, index, r);
}

static void cell_describe(const tui_table *t, int index, int col, tui_table_cell *c) {
    c->len = 0;
    c->nspan = 0;
    c->prefix_spans = 0;
    c->body_started = 0;
    c->text[0] = '\0';
    if (t->model.cell) t->model.cell(t->model.ctx, index, col, c);
}

/* ── Marked rows ───────────────────────────────────────────────────── */

/* The set of marked keys, owned by the table (tui_table.reserved[0]): a
 * sorted array.  A key is the program's row id, or the row index when it
 * gave no id callback. */
typedef struct marks {
    uint64_t (*id)(void *ctx, int index);
    void      *ctx;
    uint64_t  *keys;
    size_t     n, cap;
} marks;

static marks *marks_of(const tui_table *t) {
    return (marks *)t->reserved[0];
}

static marks *marks_get(tui_table *t) {
    marks *m = marks_of(t);
    if (!m) {
        m = calloc(1, sizeof(*m));
        t->reserved[0] = m;
    }
    return m;
}

static uint64_t row_key(const tui_table *t, int index) {
    const marks *m = marks_of(t);
    return m && m->id ? m->id(m->ctx, index) : (uint64_t)index;
}

/* The position of @p key in the set, or where it would go. */
static size_t marks_find(const marks *m, uint64_t key, int *found) {
    size_t lo = 0, hi = m->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (m->keys[mid] < key) lo = mid + 1;
        else hi = mid;
    }
    *found = lo < m->n && m->keys[lo] == key;
    return lo;
}

static int selectable(const tui_table *t, int index);

static int row_marked(const tui_table *t, int index) {
    const marks *m = marks_of(t);
    if (!m || m->n == 0 || index < 0 || index >= t->lv.count || !selectable(t, index))
        return 0;
    int found;
    marks_find(m, row_key(t, index), &found);
    return found;
}

/* ── Footer rows ───────────────────────────────────────────────────── */

/* The footer (tui_table.reserved[1]): the number of rows and the callback
 * that fills their cells. */
typedef struct footer {
    int  rows;
    void (*cell)(void *ctx, int row, int col, tui_table_cell *c);
    void *ctx;
} footer;

static const footer *footer_of(const tui_table *t) {
    return (const footer *)t->reserved[1];
}

/* The footer rows shown: none in front of a message. */
static int footer_rows(const tui_table *t) {
    const footer *f = footer_of(t);
    return f && !t->message ? f->rows : 0;
}

int tui_table_set_footer(tui_table *t, int rows,
                         void (*cell)(void *ctx, int row, int col, tui_table_cell *c),
                         void *ctx) {
    if (!t || rows < 0 || (rows > 0 && !cell)) {
        errno = EINVAL;
        return -1;
    }
    if (rows == 0) {
        free(t->reserved[1]);
        t->reserved[1] = NULL;
        return 0;
    }
    footer *f = (footer *)t->reserved[1];
    if (!f) {
        f = calloc(1, sizeof(*f));
        if (!f) return -1;
        t->reserved[1] = f;
    }
    f->rows = rows;
    f->cell = cell;
    f->ctx = ctx;
    return 0;
}

static void footer_describe(const tui_table *t, int row, int col, tui_table_cell *c) {
    c->len = 0;
    c->nspan = 0;
    c->prefix_spans = 0;
    c->body_started = 0;
    c->text[0] = '\0';
    const footer *f = footer_of(t);
    f->cell(f->ctx, row, col, c);
}

/* ── State ─────────────────────────────────────────────────────────── */

void tui_table_set_colors(tui_table *t, int colors) {
    if (!t) return;
    t->colors = colors >= 256 ? 256 : colors >= 16 ? 16 : 8;
    t->selection = tui__selection_base(t->colors);
}

void tui_table_init(tui_table *t, const tui_table_col *cols, int ncols,
                    const tui_table_model *model) {
    if (!t) return;
    memset(t, 0, sizeof(*t));
    tui_listview_init(&t->lv);
    t->cols = cols;
    t->ncols = cols && ncols > 0 ? ncols : 0;
    if (model) t->model = *model;
    t->header = tui_scheme_style(TUI_ROLE_TEXT);
    t->header.attrs = (uint16_t)(t->header.attrs | TUI_ATTR_BOLD);
    t->message_style = tui_scheme_style(TUI_ROLE_TEXT);
    t->message_style.attrs = (uint16_t)(t->message_style.attrs | TUI_ATTR_DIM);
    t->colors = 0;                    /* the screen's depth, at the first render */
    t->selection = TUI_STYLE_DEFAULT;
}

static int is_builtin_base(tui_style st) {
    static const int depths[] = { 8, 16, 256 };
    if (tui_style_eq(st, TUI_STYLE_DEFAULT)) return 1;
    for (size_t i = 0; i < sizeof depths / sizeof depths[0]; i++)
        if (tui_style_eq(st, tui__selection_base(depths[i]))) return 1;
    return 0;
}

/* Until tui_table_set_colors() sets a depth, the selection is drawn for
 * the screen's (tui_screen_colors()); a selection the program set itself
 * is its own and is kept. */
static void follow_screen(tui_table *t, const tui_screen *s) {
    if (t->colors == 0 && is_builtin_base(t->selection))
        t->selection = tui__selection_base(tui_screen_colors(s));
}

void tui_table_free(tui_table *t) {
    if (!t) return;
    free(t->reserved[1]);
    t->reserved[1] = NULL;
    marks *m = marks_of(t);
    if (m) free(m->keys);
    free(m);
    t->reserved[0] = NULL;
}

void tui_table_set_total(tui_table *t, int total) {
    if (!t) return;
    t->total = total < t->lv.count ? t->lv.count : total;
}

/* Whether row @p index can hold the selection. */
static int selectable(const tui_table *t, int index) {
    if (!t->model.row) return 1;
    tui_table_row r;
    row_describe(t, index, &r);
    return r.kind == TUI_ROW_DATA;
}

/* The nearest selectable row from @p from in direction @p dir (+1, -1),
 * or -1. */
static int scan(const tui_table *t, int from, int dir) {
    for (int i = from; i >= 0 && i < t->lv.count; i += dir)
        if (selectable(t, i)) return i;
    return -1;
}

/* Settles the selection on a data row: the nearest one in @p dir, else the
 * nearest the other way; -1 when there is none (all section rows). */
static int settle(const tui_table *t, int index, int dir) {
    int r = scan(t, index, dir);
    if (r < 0) r = scan(t, index, -dir);
    return r;
}

void tui_table_set_count(tui_table *t, int count) {
    if (!t) return;
    tui_listview_set_count(&t->lv, count);
    if (t->total < t->lv.count) t->total = t->lv.count;
    marks *m = marks_of(t);
    if (m && !m->id) {  /* keyed by index: marks past the end are gone */
        while (m->n > 0 && m->keys[m->n - 1] >= (uint64_t)t->lv.count) m->n--;
    }
    if (t->lv.count > 0) {
        int s = settle(t, t->lv.selected, 1);
        t->lv.selected = s;
        if (s >= 0) tui_listview_reveal_selected(&t->lv);
    }
}

void tui_table_select(tui_table *t, int index) {
    if (!t || t->lv.count <= 0) return;
    if (index < 0) index = 0;
    if (index >= t->lv.count) index = t->lv.count - 1;
    int s = settle(t, index, index >= t->lv.selected ? 1 : -1);
    if (s < 0) return;
    tui_listview_select(&t->lv, s);
}

int tui_table_selected(const tui_table *t) {
    return t ? t->lv.selected : -1;
}

void tui_table_set_message(tui_table *t, const char *message, tui_style st) {
    if (!t) return;
    t->message = message;
    t->message_style = st;
}

static int header_rows(const tui_table *t) {
    if (t->flags & TUI_TABLE_NO_HEADER) return 0;
    int titled = 0;
    for (int i = 0; i < t->ncols; i++)
        if (t->cols[i].title) titled = 1;
    if (!titled) return 0;
    return 1 + ((t->flags & TUI_TABLE_RULER) ? 1 : 0);
}

int tui_table_first_visible(const tui_table *t) {
    if (!t || t->lv.count <= 0 || t->message) return -1;
    return t->lv.scroll_top;
}

int tui_table_last_visible(const tui_table *t) {
    if (!t || t->lv.count <= 0 || t->lv.rows_visible <= 0 || t->message) return -1;
    int last = t->lv.scroll_top + t->lv.rows_visible - 1;
    return last < t->lv.count ? last : t->lv.count - 1;
}

static int hs_first(const tui_table *t);
static int hs_over(const tui_table *t);
static int hs_maxf(const tui_table *t);
static void hs_set(tui_table *t, int first, int over, int maxf);

/* h and Left, l and Right while the columns scroll sideways. */
static int hscroll(tui_table *t, const tui_event *ev) {
    if (!hs_over(t) || ev->type != TUI_EV_KEY || ev->mods != 0) return 0;
    int dir = ev->key == TUI_KEY_LEFT || TUI_EV_IS_CHAR(ev, 'h') ? -1
            : ev->key == TUI_KEY_RIGHT || TUI_EV_IS_CHAR(ev, 'l') ? 1 : 0;
    if (dir == 0) return 0;
    int first = hs_first(t) + dir;
    if (first >= 0 && first <= hs_maxf(t)) hs_set(t, first, 1, hs_maxf(t));
    return 1;
}

int tui_table_handle(tui_table *t, const tui_event *ev) {
    if (!t || !ev) return 0;
    tui_key k = tui__nav_key(ev);
    if ((t->flags & TUI_TABLE_MARKS) && TUI_EV_IS_CHAR(ev, ' ')) {
        /* Space marks the row under the cursor and goes down one. */
        if (t->lv.count <= 0) return 1;
        if (t->lv.selected >= 0) tui_table_toggle_mark(t, t->lv.selected);
        k = TUI_KEY_DOWN;
    }
    int cur = t->lv.selected;
    int page = tui__page(t->lv.rows_visible);
    int target, dir;
    switch (k) {
    case TUI_KEY_UP:   target = cur - 1;    dir = -1; break;
    case TUI_KEY_DOWN: target = cur + 1;    dir = 1;  break;
    case TUI_KEY_PGUP: target = cur - page; dir = -1; break;
    case TUI_KEY_PGDN: target = cur + page; dir = 1;  break;
    case TUI_KEY_HOME: target = 0;          dir = 1;  break;
    case TUI_KEY_END:  target = t->lv.count - 1; dir = -1; break;
    default:
        return hscroll(t, ev);
    }
    if (t->lv.count <= 0) return 1;
    if (target < 0) target = 0;
    if (target >= t->lv.count) target = t->lv.count - 1;
    /* Section rows are passed over; when there is nothing selectable that
     * way the search turns back, and ends on the row it started from. */
    int s = settle(t, target, dir);
    if (s >= 0) tui_listview_select(&t->lv, s);
    return 1;
}

/* ── Marked rows: the public side ──────────────────────────────────── */

void tui_table_set_row_id(tui_table *t, uint64_t (*id)(void *ctx, int index), void *ctx) {
    if (!t) return;
    marks *m = marks_get(t);
    if (!m) return;
    if (m->id != id || m->ctx != ctx) m->n = 0;  /* the keys mean something else now */
    m->id = id;
    m->ctx = ctx;
}

int tui_table_marked(const tui_table *t, int index) {
    return t ? row_marked(t, index) : 0;
}

int tui_table_marked_count(const tui_table *t) {
    const marks *m = t ? marks_of(t) : NULL;
    return m ? (int)m->n : 0;
}

int tui_table_set_marked(tui_table *t, int index, int on) {
    if (!t || index < 0 || index >= t->lv.count) {
        errno = EINVAL;
        return -1;
    }
    if (!selectable(t, index)) return 0;  /* a section row is never marked */
    marks *m = marks_get(t);
    if (!m) return -1;
    uint64_t key = row_key(t, index);
    int found;
    size_t pos = marks_find(m, key, &found);
    if (found == !!on) return 0;
    if (!on) {
        memmove(m->keys + pos, m->keys + pos + 1, (m->n - pos - 1) * sizeof(*m->keys));
        m->n--;
        return 0;
    }
    if (m->n == m->cap) {
        size_t cap = m->cap ? m->cap * 2 : 16;
        uint64_t *k = realloc(m->keys, cap * sizeof(*k));
        if (!k) return -1;
        m->keys = k;
        m->cap = cap;
    }
    memmove(m->keys + pos + 1, m->keys + pos, (m->n - pos) * sizeof(*m->keys));
    m->keys[pos] = key;
    m->n++;
    return 0;
}

int tui_table_toggle_mark(tui_table *t, int index) {
    if (!t || index < 0 || index >= t->lv.count) {
        errno = EINVAL;
        return -1;
    }
    return tui_table_set_marked(t, index, !row_marked(t, index));
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

/* Combines the set with the keys of every data row now in the list:
 * @p invert 0 adds them, 1 gives the symmetric difference. */
static int marks_combine(tui_table *t, int invert) {
    if (!t) return -1;
    marks *m = marks_get(t);
    if (!m) return -1;
    size_t cnt = t->lv.count > 0 ? (size_t)t->lv.count : 0;
    uint64_t *rows = malloc((cnt ? cnt : 1) * sizeof(*rows));
    uint64_t *out = malloc((cnt + m->n + 1) * sizeof(*out));
    if (!rows || !out) {
        free(rows);
        free(out);
        return -1;
    }
    size_t nr = 0;
    for (size_t i = 0; i < cnt; i++)
        if (selectable(t, (int)i)) rows[nr++] = row_key(t, (int)i);
    qsort(rows, nr, sizeof(*rows), cmp_u64);
    size_t w = 0;
    for (size_t i = 0; i < nr; i++)
        if (w == 0 || rows[w - 1] != rows[i]) rows[w++] = rows[i];
    nr = w;
    size_t a = 0, b = 0, n = 0;
    while (a < m->n || b < nr) {
        if (b >= nr || (a < m->n && m->keys[a] < rows[b])) {
            out[n++] = m->keys[a++];
        } else if (a >= m->n || rows[b] < m->keys[a]) {
            out[n++] = rows[b++];
        } else {
            if (!invert) out[n++] = m->keys[a];
            a++;
            b++;
        }
    }
    free(rows);
    free(m->keys);
    m->cap = cnt + m->n + 1;
    m->keys = out;
    m->n = n;
    return 0;
}

int tui_table_mark_all(tui_table *t) {
    return marks_combine(t, 0);
}

int tui_table_invert_marks(tui_table *t) {
    return marks_combine(t, 1);
}

void tui_table_clear_marks(tui_table *t) {
    marks *m = t ? marks_of(t) : NULL;
    if (m) m->n = 0;
}

int tui_table_next_marked(const tui_table *t, int after) {
    const marks *m = t ? marks_of(t) : NULL;
    if (!m || m->n == 0) return -1;
    for (int i = after < 0 ? 0 : after + 1; i < t->lv.count; i++)
        if (row_marked(t, i)) return i;
    return -1;
}

/* ── Layout ────────────────────────────────────────────────────────── */

static int cell_width(const tui_table_cell *c, int from_span);

/* The display width of the longest cell of column @p col over the data rows. */
static int column_content(const tui_table *t, int col) {
    int best = 0;
    tui_table_cell cell;
    for (int r = 0; r < t->lv.count; r++) {
        if (t->model.row) {
            tui_table_row row;
            row_describe(t, r, &row);
            if (row.kind != TUI_ROW_DATA) continue;
            /* A spanned cell takes what the columns give; it widens none. */
            if (row.span_n >= 2 && col >= row.span_first && col < row.span_first + row.span_n)
                continue;
        }
        cell_describe(t, r, col, &cell);
        int w = cell_width(&cell, 0);
        if (w > best) best = w;
    }
    return best;
}

/* Whether column @p c holds an identifier, a date or a number: never cut. */
static int col_typed(const tui_table_col *c) {
    return (c->flags & TUI_COL_TYPE_MASK) != TUI_COL_TEXT;
}

/* Whether any column of the table is typed: only such a table lets its text
 * columns shrink below their width and scrolls sideways. */
static int table_typed(const tui_table *t) {
    for (int i = 0; i < t->ncols && i < 64; i++)
        if (col_typed(&t->cols[i])) return 1;
    return 0;
}

int tui_table_widths(const tui_table *t, int cols, int *widths) {
    if (!t || !widths) return 0;
    int shown = 0, sum = 0, weights = 0;
    int minw[64];
    int typed = table_typed(t);
    for (int i = 0; i < t->ncols; i++) {
        const tui_table_col *c = &t->cols[i];
        int hide = c->hide_below > 0 && cols < c->hide_below;
        int base = c->width > 0 ? c->width : 1;
        widths[i] = hide ? 0 : base;
        if (i < 64) minw[i] = base;
        if (hide) continue;
        shown++;
        if (col_typed(c)) {
            /* Never cut: the whole content, the width only a minimum. */
            int w = column_content(t, i);
            if (w > base) widths[i] = w;
            if (i < 64) minw[i] = widths[i];
        } else if (c->flags & TUI_COL_FIT) {
            /* width: the minimum, weight: the maximum (0: none) */
            int w = column_content(t, i);
            if (c->weight > 0 && w > c->weight) w = c->weight;
            if (w > base) widths[i] = w;
        } else if (c->weight > 0) {
            weights += c->weight;
        }
        sum += widths[i];
    }
    int room = cols - GUTTER - (shown > 1 ? shown - 1 : 0);
    int avail = room - sum;
    /* Too tight: the widest FIT columns lose width first, one cell at a
     * time, never below their minimum; the weighted columns keep theirs.
     * Beside typed columns every text column then gives way, the widest
     * first, down to one cell: the typed ones are never cut. */
    for (int pass = 0; pass < 2 && avail < 0; pass++) {
        if (pass == 1 && !typed) break;
        while (avail < 0) {
            int pick = -1;
            for (int i = 0; i < t->ncols && i < 64; i++) {
                const tui_table_col *c = &t->cols[i];
                if (widths[i] == 0 || col_typed(c)) continue;
                if (pass == 0 && (!(c->flags & TUI_COL_FIT) || widths[i] <= minw[i])) continue;
                if (pass == 1 && widths[i] <= 1) continue;
                if (pick < 0 || widths[i] > widths[pick]) pick = i;
            }
            if (pick < 0) break;
            widths[pick]--;
            avail++;
        }
    }
    if (avail > 0 && weights > 0) {
        int given = 0, last = -1;
        for (int i = 0; i < t->ncols; i++) {
            const tui_table_col *c = &t->cols[i];
            if (!widths[i] || col_typed(c) || (c->flags & TUI_COL_FIT) || c->weight <= 0) continue;
            int add = avail * c->weight / weights;
            widths[i] += add;
            given += add;
            last = i;
        }
        widths[last] += avail - given;  /* the rounding goes to the last */
    } else if (avail > 0 && typed) {
        /* No weighted column beside typed ones: the last text column takes
         * the free width. */
        int last = -1;
        for (int i = 0; i < t->ncols && i < 64; i++)
            if (widths[i] && !col_typed(&t->cols[i])) last = i;
        if (last >= 0) widths[last] += avail;
    }
    return shown;
}

/* ── Sideways scrolling ────────────────────────────────────────────── */

/* The state (tui_table.reserved[2], a number, no allocation): bits 0-7 the
 * first shown column counted among the columns not hidden, bit 8 set while
 * the last layout did not fit, bits 9-16 the last first column there is. */
static unsigned hs_get(const tui_table *t) {
    return (unsigned)(uintptr_t)t->reserved[2];
}

static void hs_set(tui_table *t, int first, int over, int maxf) {
    unsigned v = (unsigned)first | (over ? 0x100u : 0u) | ((unsigned)maxf << 9);
    t->reserved[2] = (void *)(uintptr_t)v;
}

static int hs_first(const tui_table *t) { return (int)(hs_get(t) & 0xFF); }
static int hs_over(const tui_table *t) { return (int)((hs_get(t) >> 8) & 1); }
static int hs_maxf(const tui_table *t) { return (int)((hs_get(t) >> 9) & 0xFF); }

/* The window of columns, @p cols cells wide.  @p cols > 0: tui_table_widths()
 * and, when typed columns do not fit, the columns outside the window get 0
 * (as hidden ones) and the state is kept; @p from and @p to (1-based, of
 * @p of shown) say which are shown.  @return 1 while scrolled sideways. */
static int layout(tui_table *t, int cols, int *widths, int *from, int *to, int *of) {
    int n = t->ncols < 64 ? t->ncols : 64;
    tui_table tt = *t;
    tt.ncols = n;
    tui_table_widths(&tt, cols, widths);
    int idx[64], m = 0, total = GUTTER;
    for (int i = 0; i < n; i++)
        if (widths[i] > 0) {
            total += widths[i] + (m > 0 ? 1 : 0);
            idx[m++] = i;
        }
    if (m == 0 || !table_typed(t) || total <= cols) {
        hs_set(t, hs_first(t), 0, 0);
        return 0;
    }
    /* The last first column: the end of the line fits from it on. */
    int maxf = m - 1, w = GUTTER + widths[idx[m - 1]];
    while (maxf > 0 && w + 1 + widths[idx[maxf - 1]] <= cols) {
        maxf--;
        w += 1 + widths[idx[maxf]];
    }
    int first = hs_first(t) < maxf ? hs_first(t) : maxf;
    int last = first;
    w = GUTTER + widths[idx[first]];
    while (last + 1 < m && w + 1 + widths[idx[last + 1]] <= cols) {
        last++;
        w += 1 + widths[idx[last]];
    }
    for (int k = 0; k < m; k++)
        if (k < first || k > last) widths[idx[k]] = 0;
    hs_set(t, first, 1, maxf);
    *from = first + 1;
    *to = last + 1;
    *of = m;
    return 1;
}

/* The last line of a table scrolled sideways: the keys first (they stay on a
 * narrow line), then which columns are shown. */
static void draw_hint(tui_canvas line, int from, int to, int of) {
    char text[96];
    snprintf(text, sizeof(text), "h/l %scolumns %d-%d of %d%s",
             from > 1 ? "\xE2\x97\x80 " : "", from, to, of, to < of ? " \xE2\x96\xB6" : "");
    tui_style st = tui_scheme_style(TUI_ROLE_TEXT);
    st.attrs = (uint16_t)(st.attrs | TUI_ATTR_DIM);
    tui_canvas_clear(line, st);
    tui_canvas_put(line, 0, 0, text, st);
}

/* ── Styles ────────────────────────────────────────────────────────── */

/* A row's style over the text role: what the row leaves to the terminal is
 * the scheme's own plain text. */
static tui_style over_text(tui_style st) {
    tui_style tx = tui_scheme_style(TUI_ROLE_TEXT);
    if (st.fg == TUI_COLOR_DEFAULT) st.fg = tx.fg;
    if (st.bg == TUI_COLOR_DEFAULT) st.bg = tx.bg;
    st.attrs = (uint16_t)(st.attrs | tx.attrs);
    return st;
}

/* The style of a span: see tui__selection_compose(). */
static tui_style compose(const tui_table *t, tui_style row, tui_style span, int selected) {
    return tui__selection_compose(t->selection, row, span, selected);
}

/* The base of the whole selected row: the background and the attributes. */
static tui_style selected_base(const tui_table *t, tui_style row) {
    return compose(t, row, TUI_STYLE_DEFAULT, 1);
}

/* ── Cells on the screen ───────────────────────────────────────────── */

static int cell_width(const tui_table_cell *c, int from_span) {
    int w = 0;
    for (int i = from_span; i < c->nspan; i++)
        w += tui_strn_width(c->text + c->span[i].off, (size_t)(c->span[i].end - c->span[i].off));
    return w;
}

static void put_span(tui_canvas cv, int row, int col, const tui_table_cell *c, int i,
                     tui_style st) {
    char tmp[CELL_TEXT];
    size_t n = (size_t)(c->span[i].end - c->span[i].off);
    memcpy(tmp, c->text + c->span[i].off, n);
    tmp[n] = '\0';
    tui_canvas_put(cv, row, col, tmp, st);
}

/* Draws the spans from @p from at @p col of @p cv, each in its composed
 * style; @return the columns advanced. */
static int put_spans(const tui_table *t, tui_canvas cv, int row, int col,
                     const tui_table_cell *c, int from, int to, tui_style rowst,
                     int selected, tui_style *last) {
    int x = col;
    for (int i = from; i < to; i++) {
        tui_style st = compose(t, rowst, c->span[i].st, selected);
        put_span(cv, row, x, c, i, st);
        x += tui_strn_width(c->text + c->span[i].off, (size_t)(c->span[i].end - c->span[i].off));
        if (last) *last = st;
    }
    return x - col;
}

/* One cell, @p w wide, in the canvas @p cv (a sub-canvas of the cell). */
static void draw_cell(const tui_table *t, tui_canvas cv, const tui_table_cell *c, int w,
                      const tui_table_col *col, tui_style rowst, int selected) {
    int total = cell_width(c, 0);
    int pre = cell_width(c, 0) - cell_width(c, c->prefix_spans);
    tui_style last = compose(t, rowst, TUI_STYLE_DEFAULT, selected);
    if (total <= w) {
        int x = col->align == TUI_ALIGN_RIGHT ? w - total
              : col->align == TUI_ALIGN_CENTER ? (w - total) / 2 : 0;
        put_spans(t, cv, 0, x, c, 0, c->nspan, rowst, selected, NULL);
        return;
    }
    /* Too long: the prefix stays, the body is cut, and the cut shows. */
    if (pre >= w) {
        put_spans(t, cv, 0, 0, c, 0, c->prefix_spans, rowst, selected, NULL);
        return;
    }
    put_spans(t, cv, 0, 0, c, 0, c->prefix_spans, rowst, selected, &last);
    int room = w - pre - 1;  /* one cell for the ellipsis */
    tui_canvas body = tui_canvas_sub(cv, tui_rect_make(0, pre, 1, room > 0 ? room : 0));
    int used = 0;
    if (col->flags & TUI_COL_CUT_START) {
        /* The tail: draw the body shifted left so that its end is at the
         * right edge of the room, after the ellipsis. */
        int bodyw = total - pre;
        tui_canvas tail = tui_canvas_sub(cv, tui_rect_make(0, pre + 1, 1, room));
        put_spans(t, tail, 0, -(bodyw - room), c, c->prefix_spans, c->nspan, rowst,
                  selected, &last);
        tui_canvas_put(cv, 0, pre, "\xE2\x80\xA6", last);
        return;
    }
    for (int i = c->prefix_spans; i < c->nspan && used < room; i++) {
        tui_style st = compose(t, rowst, c->span[i].st, selected);
        const char *s = c->text + c->span[i].off;
        size_t n = (size_t)(c->span[i].end - c->span[i].off);
        int fit = 0;
        size_t bytes = tui_str_fit(s, room - used, &fit);
        if (bytes > n) bytes = n;
        char tmp[CELL_TEXT];
        memcpy(tmp, s, bytes);
        tmp[bytes] = '\0';
        tui_canvas_put(body, 0, used, tmp, st);
        used += fit;
        last = st;
        if (bytes < n) break;
    }
    tui_canvas_put(cv, 0, pre + used, "\xE2\x80\xA6", last);
}

static void draw_gutter(const tui_table *t, tui_canvas row, tui_style rowst, int selected,
                        const tui_table_row *r, int marked) {
    if (selected) {
        tui_style st = compose(t, rowst, tui_style_attrs(TUI_ATTR_BOLD), 1);
        tui_canvas_put(row, 0, 0, ">", st);
    }
    if (marked) {
        /* The widget's own mark, in the cell the row's glyph would take. */
        tui_style st = compose(t, rowst, tui_style_attrs(TUI_ATTR_BOLD), selected);
        tui_canvas_put(row, 0, 1, "*", st);
    } else if (r->mark[0]) {
        tui_style st = compose(t, rowst, r->mark_style, selected);
        tui_canvas_put(row, 0, 1, r->mark, st);
    }
}

static void draw_section(const tui_table *t, tui_canvas row, const tui_table_row *r) {
    tui_style st = compose(t, r->style, tui_style_attrs(TUI_ATTR_DIM), 0);
    int w = tui_canvas_cols(row);
    int x = GUTTER;
    if (r->text[0]) {
        x += tui_canvas_put(row, 0, x, r->text, st);
        x += 1;
    }
    if (x < w) tui_canvas_hline(row, 0, x, w - x, st);
}

static tui_canvas row_canvas(tui_canvas c, int r) {
    return tui_canvas_sub(c, tui_rect_make(r, 0, 1, tui_canvas_cols(c)));
}

static void draw_row(const tui_table *t, tui_canvas row, int index, int selected,
                     tui_style blank, const int *widths) {
    tui_table_row r;
    row_describe(t, index, &r);
    r.style = over_text(r.style);
    int sel = selected && r.kind == TUI_ROW_DATA;
    tui_style base = compose(t, r.style, TUI_STYLE_DEFAULT, 0);
    tui_canvas_clear(row, sel ? selected_base(t, r.style)
                              : (r.style.bg != TUI_COLOR_DEFAULT ? base : blank));
    if (r.kind == TUI_ROW_SECTION) {
        draw_section(t, row, &r);
        return;
    }
    draw_gutter(t, row, r.style, sel, &r, row_marked(t, index));
    int n = t->ncols < 64 ? t->ncols : 64;
    tui_table_cell cell;
    int x = GUTTER;
    for (int i = 0; i < n && x < tui_canvas_cols(row); i++) {
        if (widths[i] == 0) continue;
        int w = widths[i];
        int st = span_state(&r, widths, i, &w);
        if (st == 2) continue;
        cell_describe(t, index, st ? r.span_first : i, &cell);
        tui_canvas cv = tui_canvas_sub(row, tui_rect_make(0, x, 1, w));
        draw_cell(t, cv, &cell, w, &t->cols[st ? r.span_first : i], r.style, sel);
        x += w + 1;
    }
}

/* Whether the scroll bar takes the last column at the last render's size. */
static int bar_shown(const tui_table *t, int cols) {
    return !t->message && cols > 1 && tui__scrollbar_needed(t->lv.count, t->lv.rows_visible);
}

static void render_header(const tui_table *t, tui_canvas c, const int *widths) {
    if (header_rows(t) == 0) return;
    int n = t->ncols < 64 ? t->ncols : 64;
    tui_canvas hdr = row_canvas(c, 0);
    tui_canvas_clear(hdr, t->header);
    int x = GUTTER;
    for (int i = 0; i < n; i++) {
        if (widths[i] == 0) continue;
        const tui_table_col *col = &t->cols[i];
        tui_table_cell cell;
        cell.len = 0;
        cell.nspan = 0;
        cell.prefix_spans = 0;
        cell.body_started = 0;
        cell.text[0] = '\0';
        if (col->title) cell_append(&cell, col->title, TUI_STYLE_DEFAULT, 0);
        int mark = col->sort != 0 && widths[i] >= 2;
        int tw = widths[i] - (mark ? 2 : 0);
        tui_canvas cv = tui_canvas_sub(hdr, tui_rect_make(0, x, 1, tw));
        draw_cell(t, cv, &cell, tw, col, t->header, 0);
        if (mark)
            tui_canvas_put(hdr, 0, x + widths[i] - 1,
                           col->sort > 0 ? "\xE2\x96\xB2" : "\xE2\x96\xBC", t->header);
        x += widths[i] + 1;
    }
    if (t->flags & TUI_TABLE_RULER) {
        tui_canvas rule = row_canvas(c, 1);
        tui_canvas_clear(rule, TUI_STYLE_DEFAULT);
        x = GUTTER;
        for (int i = 0; i < n; i++) {
            if (widths[i] == 0) continue;
            tui_canvas seg = tui_canvas_sub(rule, tui_rect_make(0, x, 1, widths[i]));
            if (!tui_rect_is_empty(seg.clip))
                tui_screen_fill(seg.screen, seg.clip.row, seg.clip.col, seg.clip.cols,
                                0x2550, TUI_STYLE_DEFAULT);
            x += widths[i] + 1;
        }
    }
}

/* Footer row @p row in @p line: the cells under the columns' widths and
 * alignments, in the header's style, never a selection stop. */
static void draw_footer_row(const tui_table *t, tui_canvas line, int row, const int *widths) {
    int n = t->ncols < 64 ? t->ncols : 64;
    tui_canvas_clear(line, t->header);
    int x = GUTTER;
    tui_table_cell cell;
    for (int i = 0; i < n; i++) {
        if (widths[i] == 0) continue;
        footer_describe(t, row, i, &cell);
        tui_canvas cv = tui_canvas_sub(line, tui_rect_make(0, x, 1, widths[i]));
        draw_cell(t, cv, &cell, widths[i], &t->cols[i], t->header, 0);
        x += widths[i] + 1;
    }
}

/* The footer sits on the last lines of @p c (those that are not the header),
 * above the line of a table scrolled sideways (@p hint 1). */
static void render_footer(const tui_table *t, tui_canvas c, const int *widths, int hint) {
    int nf = footer_rows(t);
    int rows = tui_canvas_rows(c);
    for (int i = 0; i < nf; i++) {
        int y = rows - hint - nf + i;
        if (y < header_rows(t)) continue;
        draw_footer_row(t, row_canvas(c, y), i, widths);
    }
}

/* The canvas of the columns: @p c less the scroll bar's column. */
static tui_canvas body_of(const tui_table *t, tui_canvas c) {
    int cols = tui_canvas_cols(c);
    if (bar_shown(t, cols))
        c = tui_canvas_sub(c, tui_rect_make(0, 0, tui_canvas_rows(c), cols - 1));
    return c;
}

void tui_table_render_footer(tui_table *t, tui_canvas c) {
    if (!t) return;
    c = body_of(t, c);
    int widths[64], from = 0, to = 0, of = 0;
    int hint = layout(t, tui_canvas_cols(c), widths, &from, &to, &of);
    render_footer(t, c, widths, hint);
}

void tui_table_render_header(tui_table *t, tui_canvas c) {
    if (!t) return;
    c = body_of(t, c);
    int widths[64], from = 0, to = 0, of = 0;
    layout(t, tui_canvas_cols(c), widths, &from, &to, &of);
    render_header(t, c, widths);
}

int tui_table_render_row(tui_table *t, tui_canvas c, int index) {
    if (!t || t->message) return 0;
    c = body_of(t, c);
    if (index < t->lv.scroll_top || index >= t->lv.count ||
        index >= t->lv.scroll_top + t->lv.rows_visible)
        return 0;
    int line = header_rows(t) + (index - t->lv.scroll_top);
    if (line >= tui_canvas_rows(c)) return 0;
    int widths[64], from = 0, to = 0, of = 0;
    layout(t, tui_canvas_cols(c), widths, &from, &to, &of);
    follow_screen(t, c.screen);
    draw_row(t, row_canvas(c, line), index, index == t->lv.selected,
             tui_scheme_style(TUI_ROLE_TEXT), widths);
    return 1;
}

void tui_table_render(tui_table *t, tui_canvas c, tui_style blank) {
    if (!t) return;
    follow_screen(t, c.screen);
    int rows = tui_canvas_rows(c);
    if (t->message) {
        hs_set(t, hs_first(t), 0, 0);   /* no columns: nothing to scroll */
        tui_canvas_clear(c, blank);
        tui_canvas_put_aligned(row_canvas(c, 0), 0, t->message, TUI_ALIGN_LEFT, t->message_style);
        return;
    }
    int hdr = header_rows(t);
    int nf = footer_rows(t);
    int cols = tui_canvas_cols(c);
    int widths[64], from = 0, to = 0, of = 0;
    /* A table scrolled sideways says so on its last line; the line is
     * taken first when the columns do not fit beside a scroll bar, so
     * that the bar's own column is known at the end. */
    int body_rows = rows - hdr - nf;
    tui_listview_set_viewport(&t->lv, body_rows > 0 ? body_rows : 0);
    int hint = layout(t, tui_canvas_cols(body_of(t, c)), widths, &from, &to, &of);
    if (hint) {
        body_rows--;
        tui_listview_set_viewport(&t->lv, body_rows > 0 ? body_rows : 0);
    }
    tui_canvas_clear(c, blank);
    /* More rows than the window: the scroll bar takes the last column of
     * the rows (not of the header). */
    tui_canvas body = body_of(t, c);
    int bar = bar_shown(t, cols);
    layout(t, tui_canvas_cols(body), widths, &from, &to, &of);
    render_header(t, body, widths);
    render_footer(t, body, widths, hint);
    if (hint && rows - 1 >= hdr) draw_hint(row_canvas(c, rows - 1), from, to, of);
    for (int i = 0; i < t->lv.rows_visible; i++) {
        int index = t->lv.scroll_top + i;
        if (index >= t->lv.count) break;
        draw_row(t, row_canvas(body, hdr + i), index, index == t->lv.selected, blank, widths);
    }
    if (bar)
        tui__scrollbar(tui_canvas_sub(c, tui_rect_make(hdr, 0, body_rows > 0 ? body_rows : 0, cols)),
                       t->lv.count,
                       t->lv.scroll_top, t->lv.rows_visible);
}

/* ── Plain text ────────────────────────────────────────────────────── */

typedef struct { char *p; size_t cap, len; int cut; } plain_out;

static void plain_add(plain_out *o, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (o->len + 1 >= o->cap) {
            o->cut = 1;
            return;
        }
        o->p[o->len++] = s[i];
    }
}

static void plain_pad(plain_out *o, int n) {
    for (int i = 0; i < n; i++) plain_add(o, " ", 1);
}

/* The suffix of @p s that fits in @p cols columns. */
static const char *tail_fit(const char *s, int cols) {
    int w = tui_str_width(s);
    const char *p = s;
    while (*p && w > cols) {
        uint32_t cp;
        int k = tui_utf8_decode(p, strlen(p), &cp);
        w -= tui_cp_width(tui_cp_sanitize(cp));
        p += k;
    }
    return p;
}

static void plain_cell(plain_out *o, const tui_table_cell *c, int w,
                       const tui_table_col *col, int last) {
    const char *all = c->text;
    int total = tui_str_width(all);
    if (w <= 0) {
        plain_add(o, all, c->len);
        return;
    }
    if (total <= w) {
        int left = col->align == TUI_ALIGN_RIGHT ? w - total
                 : col->align == TUI_ALIGN_CENTER ? (w - total) / 2 : 0;
        int right = w - total - left;
        plain_pad(o, left);
        plain_add(o, all, c->len);
        if (!last) plain_pad(o, right);
        return;
    }
    size_t plen = c->prefix_spans > 0 ? c->span[c->prefix_spans - 1].end : 0;
    int pre = tui_strn_width(all, plen);
    if (pre >= w) {
        int used = 0;
        size_t n = tui_str_fit(all, w, &used);
        plain_add(o, all, n);
        if (!last) plain_pad(o, w - used);
        return;
    }
    plain_add(o, all, plen);
    int room = w - pre - 1;
    if (col->flags & TUI_COL_CUT_START) {
        const char *tail = tail_fit(all + plen, room);
        plain_add(o, "\xE2\x80\xA6", 3);
        plain_add(o, tail, strlen(tail));
        if (!last) plain_pad(o, room - tui_str_width(tail));
    } else {
        int used = 0;
        size_t n = tui_str_fit(all + plen, room, &used);
        plain_add(o, all + plen, n);
        plain_add(o, "\xE2\x80\xA6", 3);
        if (!last) plain_pad(o, room - used);
    }
}

static int plain_finish(plain_out *o) {
    o->p[o->len] = '\0';
    return o->cut ? -1 : (int)o->len;
}

/* @p index >= 0: a row; otherwise the header, or with @p frow >= 0 footer row @p frow. */
static int format_cells(const tui_table *t, int cols, int index, int frow,
                        const tui_table_row *r, char *out, size_t outsz) {
    plain_out o = { out, outsz, 0, 0 };
    if (outsz == 0) return -1;
    if (r && r->kind == TUI_ROW_SECTION) {
        plain_add(&o, r->text, strlen(r->text));
        return plain_finish(&o);
    }
    int widths[64];
    int n = t->ncols < 64 ? t->ncols : 64;
    tui_table tt = *t;
    tt.ncols = n;
    if (cols > 0) tui_table_widths(&tt, cols, widths);
    else for (int i = 0; i < n; i++) widths[i] = t->cols[i].width;
    int lastcol = -1;
    for (int i = 0; i < n; i++)
        if (cols <= 0 || widths[i] > 0) lastcol = i;
    int first = 1;
    tui_table_cell cell;
    for (int i = 0; i < n; i++) {
        if (cols > 0 && widths[i] == 0) continue;
        int sw = 0, sp = (r && index >= 0) ? span_state(r, widths, i, &sw) : 0;
        if (sp == 2) continue;
        if (!first) plain_add(&o, " ", 1);
        first = 0;
        if (sp == 1) {
            cell_describe(t, index, r->span_first, &cell);
            plain_cell(&o, &cell, cols > 0 ? sw : 0, &t->cols[r->span_first],
                       r->span_first + r->span_n - 1 >= lastcol);
            continue;
        }
        if (index >= 0) {
            cell_describe(t, index, i, &cell);
        } else if (frow >= 0) {
            footer_describe(t, frow, i, &cell);
        } else {
            cell.len = 0;
            cell.nspan = 0;
            cell.prefix_spans = 0;
            cell.body_started = 0;
            cell.text[0] = '\0';
            if (t->cols[i].title) cell_append(&cell, t->cols[i].title, TUI_STYLE_DEFAULT, 0);
        }
        plain_cell(&o, &cell, cols > 0 ? widths[i] : 0, &t->cols[i], i == lastcol);
    }
    return plain_finish(&o);
}

int tui_table_format_row(const tui_table *t, int cols, int index, char *out, size_t outsz) {
    if (!t || !out || outsz == 0 || index < 0 || index >= t->lv.count) return -1;
    tui_table_row r;
    row_describe(t, index, &r);
    return format_cells(t, cols, index, -1, &r, out, outsz);
}

int tui_table_format_header(const tui_table *t, int cols, char *out, size_t outsz) {
    if (!t || !out || outsz == 0) return -1;
    return format_cells(t, cols, -1, -1, NULL, out, outsz);
}

int tui_table_format_footer(const tui_table *t, int cols, int row, char *out, size_t outsz) {
    if (!t || !out || outsz == 0 || !footer_of(t) || row < 0 || row >= footer_of(t)->rows)
        return -1;
    return format_cells(t, cols, -1, row, NULL, out, outsz);
}
