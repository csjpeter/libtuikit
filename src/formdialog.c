/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-20 */
/* The form in a modal frame, with its optional OK and Cancel button row. */

#include "tuikit/fieldset.h"
#include "tuikit/text.h"
#include "internal.h"

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* The state of the button row lives in front of the title's text:
 * tui_dialog_form's size is part of the ABI, so it cannot grow a member. */
typedef struct form_priv {
    int   on;          /* the row is shown */
    int   focus;       /* FB_FIELDS, FB_OK or FB_CANCEL */
    char *ok, *cancel; /* the labels (private copies); NULL: the defaults */
    char  title[];
} form_priv;

enum { FB_FIELDS, FB_OK, FB_CANCEL };

static form_priv *priv_of(const tui_dialog_form *d) {
    return d->title ? (form_priv *)(void *)(d->title - offsetof(form_priv, title)) : NULL;
}

int tui_dialog_form_init(tui_dialog_form *d, const char *title, const char *hint,
                         tui_fieldset *form) {
    if (!d || !form) {
        errno = EINVAL;
        return -1;
    }
    memset(d, 0, sizeof(*d));
    d->form = form;
    char *block = tui__dup_str_at(offsetof(form_priv, title), title ? title : "");
    if (block) d->title = block + offsetof(form_priv, title);
    d->hint = tui__dup_str_at(0, hint ? hint : TUI_DIALOG_FORM_HINT);
    d->frame = tui_scheme_style(TUI_ROLE_FRAME);
    d->fill = tui_scheme_style(TUI_ROLE_TEXT);
    if (!d->title || !d->hint) {
        tui_dialog_form_free(d);
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

void tui_dialog_form_free(tui_dialog_form *d) {
    if (!d) return;
    form_priv *p = priv_of(d);
    if (p) {
        free(p->ok);
        free(p->cancel);
        free(p);
    }
    free(d->hint);
    d->title = d->hint = NULL;
}

int tui_dialog_form_buttons(tui_dialog_form *d, int on, const char *ok, const char *cancel) {
    form_priv *p = d ? priv_of(d) : NULL;
    if (!p) {
        errno = EINVAL;
        return -1;
    }
    char *o = NULL, *c = NULL;
    if (ok && !(o = tui__dup_str_at(0, ok))) {
        errno = ENOMEM;
        return -1;
    }
    if (cancel && !(c = tui__dup_str_at(0, cancel))) {
        free(o);
        errno = ENOMEM;
        return -1;
    }
    free(p->ok);
    free(p->cancel);
    p->ok = o;
    p->cancel = c;
    p->on = on != 0;
    p->focus = FB_FIELDS;
    if (p->on && strcmp(d->hint, TUI_DIALOG_FORM_HINT) == 0) {
        char *h = tui__dup_str_at(0, TUI_DIALOG_FORM_BUTTONS_HINT);
        if (h) {
            free(d->hint);
            d->hint = h;
        }
    }
    return 0;
}

static const char *ok_label(const form_priv *p) { return p->ok ? p->ok : "OK"; }
static const char *cancel_label(const form_priv *p) { return p->cancel ? p->cancel : "Cancel"; }

/* The button row is two labels in "[ x ]" boxes, two cells apart. */
static int buttons_width(const form_priv *p) {
    return tui_str_width(ok_label(p)) + tui_str_width(cancel_label(p)) + 6 + 6 + 2;
}

/* ── Keys ──────────────────────────────────────────────────────────────── */

static int is_key(const tui_event *ev, tui_key k) {
    return ev->type == TUI_EV_KEY && ev->mods == 0 && ev->key == k;
}
static int is_cancel(const tui_event *ev) {
    return ev->type == TUI_EV_KEY && (ev->key == TUI_KEY_ESC || TUI_EV_IS_CTRL(ev, 'c'));
}
static int is_enter(const tui_event *ev) { return ev->type == TUI_EV_KEY && ev->key == TUI_KEY_ENTER; }
static int is_fwd(const tui_event *ev) { return is_key(ev, TUI_KEY_TAB) || is_key(ev, TUI_KEY_DOWN); }
static int is_back(const tui_event *ev) {
    int shift_tab = ev->type == TUI_EV_KEY && ev->key == TUI_KEY_TAB && (ev->mods & TUI_MOD_SHIFT);
    return shift_tab || is_key(ev, TUI_KEY_UP);
}
static int is_side(const tui_event *ev) { return is_key(ev, TUI_KEY_LEFT) || is_key(ev, TUI_KEY_RIGHT); }

/* ── On a button ───────────────────────────────────────────────────────── */

static void to_field(tui_dialog_form *d, form_priv *p, int last) {
    p->focus = FB_FIELDS;
    if (d->form->nfields > 0) tui_fieldset_focus(d->form, last ? d->form->nfields - 1 : 0);
}

static void press(tui_dialog_form *d, form_priv *p) {
    if (p->focus == FB_CANCEL) {
        d->form->state = TUI_DIALOG_CANCELLED;
        return;
    }
    tui__fieldset_submit(d->form);
    if (d->form->state == TUI_DIALOG_OPEN) p->focus = FB_FIELDS;   /* refused: back on a field */
}

static tui_dialog_state button_handle(tui_dialog_form *d, form_priv *p, const tui_event *ev) {
    if (is_cancel(ev)) d->form->state = TUI_DIALOG_CANCELLED;
    else if (is_fwd(ev)) {
        if (p->focus == FB_OK) p->focus = FB_CANCEL;
        else to_field(d, p, 0);
    } else if (is_back(ev)) {
        if (p->focus == FB_CANCEL) p->focus = FB_OK;
        else to_field(d, p, 1);
    } else if (is_side(ev)) p->focus = p->focus == FB_OK ? FB_CANCEL : FB_OK;
    else if (is_enter(ev) || TUI_EV_IS_CHAR(ev, ' ')) press(d, p);
    return d->form->state;
}

/* ── On a field ────────────────────────────────────────────────────────── */

static void advance(tui_dialog_form *d, form_priv *p) {
    tui_fieldset *f = d->form;
    if (f->focus >= f->nfields - 1) p->focus = FB_OK;
    else tui_fieldset_focus(f, f->focus + 1);
}

static int completes(const tui_fieldset *f) {
    return f->nfields > 0 && f->fields[f->focus].kind == TUI_FIELD_TEXT && f->fields[f->focus].complete;
}

/* Enter on a field never closes the form: a chosen candidate is taken, a
 * completing field opens its list, anything else moves on. */
static tui_dialog_state field_enter(tui_dialog_form *d, form_priv *p, const tui_event *ev) {
    tui_fieldset *f = d->form;
    if (f->ncand > 0 && f->cand_sel >= 0) return tui_fieldset_handle(f, ev);
    if (f->ncand > 0) f->ncand = 0;
    else if (completes(f)) {
        tui_fieldset_update_completion(f);
        if (f->ncand > 0) return f->state;
    }
    advance(d, p);
    return f->state;
}

static tui_dialog_state field_handle(tui_dialog_form *d, form_priv *p, const tui_event *ev) {
    tui_fieldset *f = d->form;
    if (is_enter(ev)) return field_enter(d, p, ev);
    if (f->ncand == 0 && is_fwd(ev)) {
        advance(d, p);
        return f->state;
    }
    if (f->ncand == 0 && is_back(ev) && f->focus <= 0) {
        p->focus = FB_CANCEL;
        return f->state;
    }
    return tui_fieldset_handle(f, ev);
}

tui_dialog_state tui_dialog_form_handle(tui_dialog_form *d, const tui_event *ev) {
    if (!d || !d->form || !ev) return TUI_DIALOG_CANCELLED;
    if (d->form->state != TUI_DIALOG_OPEN) return d->form->state;
    form_priv *p = priv_of(d);
    if (!p || !p->on) return tui_fieldset_handle(d->form, ev);
    return p->focus == FB_FIELDS ? field_handle(d, p, ev) : button_handle(d, p, ev);
}

/* ── Drawing ───────────────────────────────────────────────────────────── */

/* A text field is shown this many columns wide at least; a longer buffer
 * widens it up to FORM_VALUE_MAX. */
#define FORM_VALUE_MIN 24
#define FORM_VALUE_MAX 48
/* Rows kept for the completion drop-down when a field completes. */
#define FORM_CAND_ROWS 5

static int choice_width(const tui_field *fl) {
    int widest = 0;
    for (int k = 0; k < fl->nchoices; k++) {
        int cw = fl->choices[k] ? tui_str_width(fl->choices[k]) + 4 : 0;   /* "< x >" */
        if (cw > widest) widest = cw;
    }
    return widest;
}

/* The widest label and value of the fields; *comp is set when one completes. */
static void measure(const tui_fieldset *f, int *label_w, int *value_w, int *comp) {
    *label_w = 0;
    *value_w = FORM_VALUE_MIN;
    *comp = 0;
    for (int i = 0; i < f->nfields; i++) {
        const tui_field *fl = &f->fields[i];
        int w = fl->label ? tui_str_width(fl->label) : 0;
        int vw = fl->kind == TUI_FIELD_CHOICE ? choice_width(fl) : (int)fl->edit.size;
        if (w > *label_w) *label_w = w;
        if (vw > *value_w) *value_w = vw;
        if (fl->kind != TUI_FIELD_CHOICE && fl->complete) *comp = 1;
    }
    if (*value_w > FORM_VALUE_MAX) *value_w = FORM_VALUE_MAX;
    if (*label_w > 0) (*label_w)++;
}

static int widest(int a, int b) { return a > b ? a : b; }

static void draw_buttons(const tui_dialog_form *d, const form_priv *p, tui_canvas row) {
    tui_style fs = tui__button_focus(tui_selection_style());
    int x = widest((tui_canvas_cols(row) - buttons_width(p)) / 2, 0);
    x += tui_canvas_put(row, 0, x, "[ ", d->fill);
    x += tui_canvas_put(row, 0, x, ok_label(p), p->focus == FB_OK ? fs : d->fill);
    x += tui_canvas_put(row, 0, x, " ]", d->fill) + 2;
    x += tui_canvas_put(row, 0, x, "[ ", d->fill);
    x += tui_canvas_put(row, 0, x, cancel_label(p), p->focus == FB_CANCEL ? fs : d->fill);
    tui_canvas_put(row, 0, x, " ]", d->fill);
}

/* The fields, then (when on) the button row on the last row of @p inner. */
static void draw_inside(tui_dialog_form *d, const form_priv *p, tui_canvas inner) {
    tui_fieldset *f = d->form;
    if (!p->on || tui_canvas_rows(inner) < 2) {
        tui_fieldset_render(f, inner);
        return;
    }
    int saved = f->focus;
    if (p->focus != FB_FIELDS) f->focus = -1;     /* no field is focused on a button */
    tui_fieldset_render(f, tui_canvas_sub(inner, tui_rect_make(0, 0, tui_canvas_rows(inner) - 1,
                                                               tui_canvas_cols(inner))));
    f->focus = saved;
    draw_buttons(d, p, tui_canvas_sub(inner, tui_rect_make(tui_canvas_rows(inner) - 1, 0, 1,
                                                           tui_canvas_cols(inner))));
}

void tui_dialog_form_render(tui_dialog_form *d, tui_canvas c) {
    const form_priv *p = d ? priv_of(d) : NULL;
    if (!p || !d->form || !c.screen) return;
    tui_fieldset *f = d->form;
    int avail_w = tui_canvas_cols(c) - 2, avail_h = tui_canvas_rows(c) - 2;

    int label_w, value_w, comp;
    measure(f, &label_w, &value_w, &comp);
    int inner_w = label_w + value_w;
    inner_w = widest(inner_w, tui_str_width(d->title) + 2);
    inner_w = widest(inner_w, tui_str_width(d->hint) + 2);
    if (p->on) inner_w = widest(inner_w, buttons_width(p));
    if (inner_w > avail_w - 4) inner_w = avail_w - 4;
    inner_w = widest(inner_w, 1);

    /* The fields, the room of the drop-down, a row for the error, the buttons. */
    int h = f->nfields + (comp ? FORM_CAND_ROWS : 0) + 1 + (p->on ? 1 : 0) + 2;
    if (h > avail_h) h = avail_h;

    tui_rect box = tui_rect_center(tui_canvas_rect(c), h, inner_w + 4);
    tui_canvas_fill(c, box, d->fill);
    tui_canvas_box(c, box, d->title, d->frame);
    if (d->hint[0] && box.rows > 0)
        tui_canvas_put(tui_canvas_sub(c, tui_rect_make(box.row + box.rows - 1, box.col + 1, 1,
                                                       box.cols - 2)),
                       0, 1, d->hint, d->frame);
    draw_inside(d, p, tui_canvas_sub(c, tui_rect_make(box.row + 1, box.col + 2, box.rows - 2,
                                                      box.cols - 4)));
}
