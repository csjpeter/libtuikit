/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* The form: fields, focus, a completion drop-down and validation. */

/*
 * The form: fields, focus, a completion drop-down, validation.
 * Completion follows email-cli's compose dialog: the token is the text
 * after the last separator before the cursor, leading spaces skipped, and
 * an accepted candidate replaces exactly that token.
 */

#include "tuikit/fieldset.h"
#include "internal.h"
#include "tuikit/text.h"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void tui_field_text(tui_field *fl, const char *label, char *buf, size_t size,
                         const char *initial) {
    if (!fl) return;
    memset(fl, 0, sizeof(*fl));
    fl->kind = TUI_FIELD_TEXT;
    fl->label = label;
    tui_lineedit_init(&fl->edit, buf, size, initial);
}

void tui_field_choice(tui_field *fl, const char *label,
                           const char *const *choices, int n, int selected) {
    if (!fl) return;
    memset(fl, 0, sizeof(*fl));
    fl->kind = TUI_FIELD_CHOICE;
    fl->label = label;
    fl->choices = choices;
    fl->nchoices = choices && n > 0 ? n : 0;
    if (selected < 0) selected = 0;
    if (selected >= fl->nchoices) selected = fl->nchoices > 0 ? fl->nchoices - 1 : 0;
    fl->choice = selected;
}

void tui_fieldset_init(tui_fieldset *f, tui_field *fields, int n) {
    if (!f) return;
    memset(f, 0, sizeof(*f));
    f->fields = fields;
    f->nfields = fields && n > 0 ? n : 0;
    f->state = TUI_DIALOG_OPEN;
    /* The palette's roles (policies/tui-interface-model.md). */
    f->label_style = tui_scheme_style(TUI_ROLE_TEXT);
    f->focus_style = tui_scheme_style(TUI_ROLE_ACCENT);
    f->value_style = tui_scheme_style(TUI_ROLE_INPUT);
    f->cand_style = tui_scheme_style(TUI_ROLE_TEXT);
    f->cand_sel_style = tui_selection_style();
    f->error_style = tui_scheme_style(TUI_ROLE_ERROR);
}

void tui_fieldset_free(tui_fieldset *f) {
    if (!f) return;
    for (int i = 0; i < f->nfields; i++)
        if (f->fields[i].kind == TUI_FIELD_TEXT) tui_lineedit_free(&f->fields[i].edit);
}

static tui_field *focused(tui_fieldset *f) {
    if (f->nfields == 0) return NULL;
    return &f->fields[f->focus];
}

void tui_fieldset_focus(tui_fieldset *f, int i) {
    if (!f || f->nfields == 0) return;
    if (i < 0) i = 0;
    if (i >= f->nfields) i = f->nfields - 1;
    f->focus = i;
    f->ncand = 0;
}

void tui_fieldset_set_error(tui_fieldset *f, const char *msg) {
    if (!f) return;
    f->error[0] = '\0';
    if (msg) {
        size_t n = strlen(msg);
        if (n >= sizeof(f->error)) n = sizeof(f->error) - 1;
        memcpy(f->error, msg, n);
        f->error[n] = '\0';
    }
}

/* Start of the token being typed in a text field: after the last
 * separator before the cursor, leading spaces skipped. */
static size_t token_start(const tui_field *fl) {
    const tui_lineedit *le = &fl->edit;
    size_t start = 0;
    if (fl->separators) {
        for (size_t i = le->cur; i > 0; i--) {
            if (strchr(fl->separators, le->buf[i - 1])) {
                start = i;
                break;
            }
        }
    }
    while (start < le->cur && le->buf[start] == ' ') start++;
    return start;
}

void tui_fieldset_update_completion(tui_fieldset *f) {
    if (!f) return;
    f->ncand = 0;
    f->cand_sel = -1;                  /* nothing chosen until Down */
    tui_field *fl = focused(f);
    if (!fl || fl->kind != TUI_FIELD_TEXT || !fl->complete || !fl->edit.buf) return;
    size_t start = token_start(fl);
    char tok[512];
    size_t n = fl->edit.cur - start;
    if (n >= sizeof(tok)) n = sizeof(tok) - 1;
    memcpy(tok, fl->edit.buf + start, n);
    tok[n] = '\0';
    int got = fl->complete(f->user, f->focus, tok, f->cand, TUI_FIELDSET_CAND_MAX);
    if (got < 0) got = 0;
    if (got > TUI_FIELDSET_CAND_MAX) got = TUI_FIELDSET_CAND_MAX;
    f->ncand = got;
}

static void accept_candidate(tui_fieldset *f) {
    tui_field *fl = focused(f);
    const char *text = f->cand[f->cand_sel].text;
    tui_lineedit_replace(&fl->edit, token_start(fl), fl->edit.cur, text ? text : "");
    f->ncand = 0;
}

/* Tab with the drop-down open: the token becomes the longest prefix every
 * candidate shares, when that is longer than what was typed.  Cut on a
 * character boundary. */
static void insert_common_prefix(tui_fieldset *f) {
    tui_field *fl = focused(f);
    const char *first = f->cand[0].text ? f->cand[0].text : "";
    size_t n = strlen(first);
    for (int i = 1; i < f->ncand; i++) {
        const char *t = f->cand[i].text ? f->cand[i].text : "";
        size_t k = 0;
        while (k < n && t[k] == first[k]) k++;
        n = k;
    }
    while (n > 0 && ((unsigned char)first[n] & 0xC0) == 0x80) n--;
    size_t start = token_start(fl);
    if (n <= fl->edit.cur - start) return;
    char prefix[512];
    if (n >= sizeof(prefix)) n = sizeof(prefix) - 1;
    memcpy(prefix, first, n);
    prefix[n] = '\0';
    int complete = f->ncand == 1;      /* the one candidate, written out */
    tui_lineedit_replace(&fl->edit, start, fl->edit.cur, prefix);
    if (complete) f->ncand = 0;
    else tui_fieldset_update_completion(f);
}

static void move_focus(tui_fieldset *f, int dir) {
    if (f->nfields == 0) return;
    tui_fieldset_focus(f, (f->focus + dir + f->nfields) % f->nfields);
}

static tui_dialog_state submit(tui_fieldset *f) {
    if (f->validate) {
        char err[sizeof(f->error)];
        err[0] = '\0';
        int to = f->validate(f->user, f, err, sizeof(err));
        if (to >= 0) {
            tui_fieldset_set_error(f, err);
            tui_fieldset_focus(f, to);
            return f->state;
        }
    }
    f->state = TUI_DIALOG_OK;
    return f->state;
}

tui_dialog_state tui_fieldset_handle(tui_fieldset *f, const tui_event *ev) {
    if (!f || !ev) return f ? f->state : TUI_DIALOG_CANCELLED;
    if (f->state != TUI_DIALOG_OPEN) return f->state;
    tui_field *fl = focused(f);
    int key = ev->type == TUI_EV_KEY;
    int plain = key && ev->mods == 0;
    int cancel = key && (ev->key == TUI_KEY_ESC || TUI_EV_IS_CTRL(ev, 'c'));

    if (f->ncand > 0) {
        /* Down moves onto the list, Up back and, from its first row, into
         * the field again; Enter takes a chosen candidate only; Tab fills
         * in what the candidates share.  (Decided by the human, TUI-17.) */
        if (plain && ev->key == TUI_KEY_DOWN) {
            if (f->cand_sel < f->ncand - 1) f->cand_sel++;
            return f->state;
        }
        if (plain && ev->key == TUI_KEY_UP) {
            if (f->cand_sel >= 0) f->cand_sel--;
            return f->state;
        }
        if (plain && ev->key == TUI_KEY_ENTER && f->cand_sel >= 0) {
            accept_candidate(f);
            return f->state;
        }
        if (plain && ev->key == TUI_KEY_TAB) {
            insert_common_prefix(f);
            return f->state;
        }
        if (cancel) {                 /* closes the drop-down, keeps the text */
            f->ncand = 0;
            return f->state;
        }
    }
    if (cancel) {
        f->state = TUI_DIALOG_CANCELLED;
        return f->state;
    }
    if (key && ev->key == TUI_KEY_ENTER) return submit(f);
    if ((plain && (ev->key == TUI_KEY_TAB || ev->key == TUI_KEY_DOWN))) {
        move_focus(f, +1);
        return f->state;
    }
    if ((key && ev->key == TUI_KEY_TAB && (ev->mods & TUI_MOD_SHIFT)) ||
        (plain && ev->key == TUI_KEY_UP)) {
        move_focus(f, -1);
        return f->state;
    }
    if (!fl) return f->state;
    if (fl->kind == TUI_FIELD_CHOICE) {
        if (fl->nchoices > 0) {
            if (plain && ev->key == TUI_KEY_LEFT)
                fl->choice = (fl->choice + fl->nchoices - 1) % fl->nchoices;
            else if ((plain && ev->key == TUI_KEY_RIGHT) || TUI_EV_IS_CHAR(ev, ' '))
                fl->choice = (fl->choice + 1) % fl->nchoices;
        }
        return f->state;
    }
    if (tui_lineedit_handle(&fl->edit, ev) == TUI_EDIT_CHANGED) {
        f->error[0] = '\0';
        tui_fieldset_update_completion(f);
    }
    return f->state;
}

int tui_fieldset_render(tui_fieldset *f, tui_canvas c) {
    if (!f || !c.screen) return 0;
    int rows = tui_canvas_rows(c), cols = tui_canvas_cols(c);
    int label_w = 0;
    for (int i = 0; i < f->nfields; i++) {
        int w = f->fields[i].label ? tui_str_width(f->fields[i].label) : 0;
        if (w > label_w) label_w = w;
    }
    if (label_w > 0) label_w++;                  /* a space after the labels */
    if (label_w > cols) label_w = cols;
    tui_screen_set_cursor(c.screen, 0, 0, 0);

    int r = 0;
    for (int i = 0; i < f->nfields && r < rows; i++, r++) {
        tui_field *fl = &f->fields[i];
        int is_focus = i == f->focus;
        tui_canvas row = tui_canvas_sub(c, tui_rect_make(r, 0, 1, cols));
        tui_canvas_clear(row, f->value_style);
        if (fl->label) tui_canvas_put(row, 0, 0, fl->label, is_focus ? f->focus_style : f->label_style);
        tui_canvas value = tui_canvas_sub(row, tui_rect_make(0, label_w, 1, cols - label_w));
        if (fl->kind == TUI_FIELD_CHOICE) {
            const char *text = fl->nchoices > 0 && fl->choices[fl->choice] ? fl->choices[fl->choice] : "";
            if (is_focus) {
                int w = tui_canvas_put(value, 0, 0, "< ", f->focus_style);
                w += tui_canvas_put(value, 0, w, text, f->focus_style);
                tui_canvas_put(value, 0, w, " >", f->focus_style);
            } else {
                tui_canvas_put(value, 0, 0, text, f->value_style);
            }
        } else if (is_focus) {
            tui_lineedit_render(&fl->edit, value, NULL, tui__input_style(f->value_style, 1));
        } else if (fl->edit.buf) {
            tui_canvas_put(value, 0, 0, fl->edit.buf, f->value_style);
        }
        if (is_focus) {
            for (int k = 0; k < f->ncand && r + 1 < rows; k++) {
                r++;
                tui_canvas line = tui_canvas_sub(c, tui_rect_make(r, 0, 1, cols));
                tui_canvas_clear(line, f->value_style);
                int chosen = k == f->cand_sel;
                tui_style st = chosen ? f->cand_sel_style : f->cand_style;
                /* The palette's selection is the table's: dark blue over
                 * the item row and '>' where the others have blanks. */
                if (chosen && tui__is_default_selection(st))
                    st = tui__selection_compose(tui__selection_base(tui_screen_colors(c.screen)),
                                                f->value_style, TUI_STYLE_DEFAULT, 1);
                const char *shown = f->cand[k].label ? f->cand[k].label : f->cand[k].text;
                tui_canvas item = tui_canvas_sub(line, tui_rect_make(0, label_w, 1, cols - label_w));
                tui_canvas_clear(item, st);
                tui_style mark = st;
                if (chosen) mark.attrs = (uint16_t)(mark.attrs | TUI_ATTR_BOLD);
                tui_canvas_put(item, 0, 0, chosen ? ">" : " ", mark);
                tui_canvas_put(item, 0, 2, shown ? shown : "", st);
            }
        }
    }
    if (f->error[0] && r < rows) {
        tui_canvas line = tui_canvas_sub(c, tui_rect_make(r, 0, 1, cols));
        tui_canvas_clear(line, f->value_style);
        tui_canvas_put_aligned(line, 0, f->error, TUI_ALIGN_LEFT, f->error_style);
        r++;
    }
    return r;
}

/* ── The form in a modal frame (TUI-131) ─────────────────────────────── */

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *p = malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

/* The state of the optional button row lives in front of the title's text:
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
    if (!title) title = "";
    form_priv *p = malloc(sizeof(*p) + strlen(title) + 1);
    if (p) {
        memset(p, 0, sizeof(*p));
        strcpy(p->title, title);
        d->title = p->title;
    }
    d->hint = dup_str(hint ? hint : TUI_DIALOG_FORM_HINT);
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
    char *o = ok ? dup_str(ok) : NULL, *c = cancel ? dup_str(cancel) : NULL;
    if ((ok && !o) || (cancel && !c)) {
        free(o);
        free(c);
        errno = ENOMEM;
        return -1;
    }
    free(p->ok);
    free(p->cancel);
    p->ok = o;
    p->cancel = c;
    p->on = on != 0;
    p->focus = FB_FIELDS;
    if (p->on && d->hint && strcmp(d->hint, TUI_DIALOG_FORM_HINT) == 0) {
        char *h = dup_str(TUI_DIALOG_FORM_BUTTONS_HINT);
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

static tui_dialog_state form_handle_buttons(tui_dialog_form *d, form_priv *p, const tui_event *ev) {
    tui_fieldset *f = d->form;
    int key = ev->type == TUI_EV_KEY;
    int plain = key && ev->mods == 0;
    int back = key && ev->key == TUI_KEY_TAB && (ev->mods & TUI_MOD_SHIFT);
    int fwd = plain && ev->key == TUI_KEY_TAB;
    int list_open = f->ncand > 0;

    if (p->focus != FB_FIELDS) {
        if (key && (ev->key == TUI_KEY_ESC || TUI_EV_IS_CTRL(ev, 'c'))) {
            f->state = TUI_DIALOG_CANCELLED;
        } else if (fwd || (plain && ev->key == TUI_KEY_DOWN)) {
            if (p->focus == FB_OK) p->focus = FB_CANCEL;
            else {
                p->focus = FB_FIELDS;
                if (f->nfields > 0) tui_fieldset_focus(f, 0);
            }
        } else if (back || (plain && ev->key == TUI_KEY_UP)) {
            if (p->focus == FB_CANCEL) p->focus = FB_OK;
            else {
                p->focus = FB_FIELDS;
                if (f->nfields > 0) tui_fieldset_focus(f, f->nfields - 1);
            }
        } else if (plain && (ev->key == TUI_KEY_LEFT || ev->key == TUI_KEY_RIGHT)) {
            p->focus = p->focus == FB_OK ? FB_CANCEL : FB_OK;
        } else if ((key && ev->key == TUI_KEY_ENTER) || TUI_EV_IS_CHAR(ev, ' ')) {
            if (p->focus == FB_CANCEL) f->state = TUI_DIALOG_CANCELLED;
            else {
                submit(f);
                if (f->state == TUI_DIALOG_OPEN) p->focus = FB_FIELDS;  /* refused: on the field */
            }
        }
        return f->state;
    }

    /* On a field.  Enter never closes the form here. */
    if (key && ev->key == TUI_KEY_ENTER) {
        if (list_open && f->cand_sel >= 0) return tui_fieldset_handle(f, ev);  /* takes it */
        if (list_open) f->ncand = 0;
        else if (f->nfields > 0 && f->fields[f->focus].kind == TUI_FIELD_TEXT &&
                 f->fields[f->focus].complete) {
            tui_fieldset_update_completion(f);                /* a list field: opens the list */
            if (f->ncand > 0) return f->state;
        }
        if (f->focus >= f->nfields - 1) p->focus = FB_OK;
        else tui_fieldset_focus(f, f->focus + 1);
        return f->state;
    }
    if (!list_open && (fwd || (plain && ev->key == TUI_KEY_DOWN))) {
        if (f->focus >= f->nfields - 1) p->focus = FB_OK;
        else tui_fieldset_focus(f, f->focus + 1);
        return f->state;
    }
    if (!list_open && (back || (plain && ev->key == TUI_KEY_UP)) && f->focus <= 0) {
        p->focus = FB_CANCEL;
        return f->state;
    }
    return tui_fieldset_handle(f, ev);
}

tui_dialog_state tui_dialog_form_handle(tui_dialog_form *d, const tui_event *ev) {
    if (!d || !d->form || !ev) return TUI_DIALOG_CANCELLED;
    if (d->form->state != TUI_DIALOG_OPEN) return d->form->state;
    form_priv *p = priv_of(d);
    if (p && p->on) return form_handle_buttons(d, p, ev);
    return tui_fieldset_handle(d->form, ev);
}

/* A text field is shown this many columns wide at least; a longer buffer
 * widens it up to FORM_VALUE_MAX. */
#define FORM_VALUE_MIN 24
#define FORM_VALUE_MAX 48
/* Rows kept for the completion drop-down when a field completes. */
#define FORM_CAND_ROWS 5

void tui_dialog_form_render(tui_dialog_form *d, tui_canvas c) {
    if (!d || !d->form || !c.screen) return;
    tui_fieldset *f = d->form;
    int avail_w = tui_canvas_cols(c) - 2, avail_h = tui_canvas_rows(c) - 2;

    form_priv *p = priv_of(d);
    int btn = p && p->on;
    int label_w = 0, value_w = FORM_VALUE_MIN, completes = 0;
    for (int i = 0; i < f->nfields; i++) {
        const tui_field *fl = &f->fields[i];
        int w = fl->label ? tui_str_width(fl->label) : 0;
        if (w > label_w) label_w = w;
        if (fl->kind == TUI_FIELD_CHOICE) {
            for (int k = 0; k < fl->nchoices; k++) {
                int cw = fl->choices[k] ? tui_str_width(fl->choices[k]) + 4 : 0;   /* "< x >" */
                if (cw > value_w) value_w = cw;
            }
        } else {
            int bw = fl->edit.size > 0 ? (int)fl->edit.size : 0;
            if (bw > value_w) value_w = bw;
            if (fl->complete) completes = 1;
        }
    }
    if (value_w > FORM_VALUE_MAX) value_w = FORM_VALUE_MAX;
    if (label_w > 0) label_w++;
    int inner_w = label_w + value_w;
    int tw = tui_str_width(d->title) + 2, hw = tui_str_width(d->hint) + 2;
    if (tw > inner_w) inner_w = tw;
    if (hw > inner_w) inner_w = hw;
    if (btn && buttons_width(p) > inner_w) inner_w = buttons_width(p);
    if (inner_w > avail_w - 4) inner_w = avail_w - 4;
    if (inner_w < 1) inner_w = 1;

    /* The fields, the room of the drop-down, and a row for the error. */
    int rows = f->nfields + (completes ? FORM_CAND_ROWS : 0) + 1 + (btn ? 1 : 0);
    int h = rows + 2;
    if (h > avail_h) h = avail_h;
    int w = inner_w + 4;

    tui_rect box = tui_rect_center(tui_canvas_rect(c), h, w);
    tui_canvas_fill(c, box, d->fill);
    tui_canvas_box(c, box, d->title, d->frame);
    if (d->hint[0] && box.rows > 0)
        tui_canvas_put(tui_canvas_sub(c, tui_rect_make(box.row + box.rows - 1, box.col + 1, 1,
                                                       box.cols - 2)),
                       0, 1, d->hint, d->frame);
    tui_canvas inner = tui_canvas_sub(c, tui_rect_make(box.row + 1, box.col + 2, box.rows - 2,
                                                       box.cols - 4));
    if (!btn || tui_canvas_rows(inner) < 2) {
        tui_fieldset_render(f, inner);
        return;
    }
    int saved = f->focus;
    if (p->focus != FB_FIELDS) f->focus = -1;     /* no field is focused on a button */
    tui_fieldset_render(f, tui_canvas_sub(inner, tui_rect_make(0, 0, tui_canvas_rows(inner) - 1,
                                                               tui_canvas_cols(inner))));
    f->focus = saved;
    tui_canvas last = tui_canvas_sub(inner, tui_rect_make(tui_canvas_rows(inner) - 1, 0, 1,
                                                          tui_canvas_cols(inner)));
    tui_style fs = tui__button_focus(tui_selection_style());
    int start = (tui_canvas_cols(last) - buttons_width(p)) / 2;
    if (start < 0) start = 0;
    char lab[128];
    snprintf(lab, sizeof lab, "[ %s ]", ok_label(p));
    int bw = tui_canvas_put(last, 0, start, lab, p->focus == FB_OK ? fs : d->fill);
    snprintf(lab, sizeof lab, "[ %s ]", cancel_label(p));
    tui_canvas_put(last, 0, start + bw + 2, lab, p->focus == FB_CANCEL ? fs : d->fill);
}
