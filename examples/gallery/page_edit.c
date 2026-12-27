/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the pages of editing and forms (lineedit, textedit, cmdline, fieldset, settingdialog). */

#include "gallery.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── lineedit ────────────────────────────────────────────────────────── */

typedef struct {
    tui_lineedit le;
    tui_history  history;
    int          use_history;
    char         buf[256];
    char         said[300];
} le_state;

static const char *const g_le_initial_names[] = { "empty", "long, scrolls", "wide characters" };
static const char *const g_le_initials[] = {
    "", "The quick brown fox jumps over the lazy dog and keeps running far past the right edge of the input",
    "\xE4\xB8\xAD\xE6\x96\x87 \xC3\xA1rv\xC3\xADzt\xC5\xB1r\xC5\x91 \xE4\xB8\xAD\xE6\x96\x87" };
static const char *const g_le_hist[] = { "none", "Up and Down browse it" };
static const char *const g_le_tab[] = { "none", "Tab completes 'he' to 'hello world'" };
static const gal_option g_le_opts[] = {
    { "text", "tui_lineedit_set_text", g_le_initial_names, 3 },
    { "history", "tui_history_add", g_le_hist, 2 },
    { "tab hook", "tui_lineedit.tab_fn", g_le_tab, 2 } };

static void le_tab(tui_lineedit *le) {
    if (le->len >= 2 && strncmp(le->buf, "he", 2) == 0) tui_lineedit_set_text(le, "hello world");
}

static void le_setup(void *st, const int *v) {
    le_state *s = st;
    tui_lineedit_init(&s->le, s->buf, sizeof s->buf, g_le_initials[v[0]]);
    s->use_history = v[1];
    if (v[1]) {
        tui_history_init(&s->history, 20);
        tui_history_add(&s->history, "first line");
        tui_history_add(&s->history, "second line");
        s->le.history = &s->history;
    }
    if (v[2]) s->le.tab_fn = le_tab;
    snprintf(s->said, sizeof s->said, "Enter accepts, Ctrl-D on an empty line is end of input.");
}

static void le_teardown(void *st) {
    le_state *s = st;
    tui_lineedit_free(&s->le);
    if (s->use_history) tui_history_free(&s->history);
}

static int le_key(void *st, const tui_event *ev) {
    le_state *s = st;
    switch (tui_lineedit_handle(&s->le, ev)) {
    case TUI_EDIT_IGNORED: return GK_PASS;
    case TUI_EDIT_ACCEPT:
        snprintf(s->said, sizeof s->said, "accepted: \"%.200s\"", s->buf);
        if (s->use_history) tui_history_add(&s->history, s->buf);
        tui_lineedit_set_text(&s->le, "");
        break;
    case TUI_EDIT_CANCEL: return GK_LEAVE;
    case TUI_EDIT_EOF: snprintf(s->said, sizeof s->said, "end of input (Ctrl-D)"); break;
    default: break;
    }
    return GK_USED;
}

static void le_draw(void *st, tui_canvas c) {
    le_state *s = st;
    tui_lineedit_render(&s->le, tui_canvas_sub(c, tui_rect_make(0, 0, 1, tui_canvas_cols(c))), "Input> ",
                        gal_plain());
    gal_linef(c, 2, TUI_STYLE_OK, "%s", s->said);
    gal_linef(c, 4, TUI_STYLE_HINT, "cursor at byte %zu of %zu, column %d, first column shown %d",
              s->le.cur, s->le.len, tui_lineedit_cursor_col(&s->le), s->le.scroll);
    gal_line(c, 6, "Keys: Left Right Home End, ctrl-a ctrl-e, ctrl-k ctrl-u ctrl-w, ctrl-y,", gal_plain());
    gal_line(c, 7, "Backspace Delete, alt-b alt-f; paste works.  tui_readline() and", gal_plain());
    gal_line(c, 8, "tui_lineedit_run() read a line without a full screen: see their man pages.", gal_plain());
}

static const tui_statusline_hint g_le_hints[] = { { "Enter", "accept", 4 }, { "Tab", "complete", 3 } };

const gal_page gal_page_lineedit = {
    "lineedit", "Editing and forms", "lineedit", "tui_lineedit_render",
    "One line of editing: cursor, kill and yank, scrolling, history, a Tab hook.",
    g_le_opts, 3, g_le_hints, 2, sizeof(le_state), le_setup, le_teardown, le_key, le_draw, NULL, NULL };

/* ── textedit ────────────────────────────────────────────────────────── */

typedef struct { tui_textedit te; char buf[400]; } te_state;

static const char *const g_te_texts[] = {
    "", "First line\nSecond line, which is long enough to be wrapped or scrolled sideways depending on the mode\n"
    "Third line\n\tTabbed\n\nFifth\nSixth\nSeventh\nEighth\nNinth\nTenth\nEleventh\nTwelfth\nThirteenth\n",
    "\xE4\xB8\xAD\xE6\x96\x87 wide, \xC3\xA1\xC3\xA9\xC3\xAD\xC3\xB3\xC3\xB6\xC5\x91\xC3\xBA\xC3\xBC\xC5\xB1 accents\n" };
static const char *const g_te_names[] = { "empty", "long, many lines", "wide and accents" };
static const char *const g_te_wrap[] = { "scroll sideways", "wrap" };
static const char *const g_te_limit[] = { "400 bytes", "60 bytes" };
static const gal_option g_te_opts[] = {
    { "text", "tui_textedit_set_text", g_te_names, 3 },
    { "long lines", "tui_textedit_set_wrap", g_te_wrap, 2 },
    { "buffer", "tui_textedit_insert", g_te_limit, 2 } };

static void te_setup(void *st, const int *v) {
    te_state *s = st;
    tui_textedit_init(&s->te, s->buf, v[2] ? 60 : sizeof s->buf, g_te_texts[v[0]]);
    tui_textedit_set_wrap(&s->te, v[1]);
}

static int te_key(void *st, const tui_event *ev) {
    return tui_textedit_handle(&((te_state *)st)->te, ev) ? GK_USED : GK_PASS;
}

static void te_draw(void *st, tui_canvas c) {
    te_state *s = st;
    int rows = tui_canvas_rows(c), line, col;
    char summary[80];
    tui_textedit_render(&s->te, tui_canvas_sub(c, tui_rect_make(0, 0, rows - 2, tui_canvas_cols(c))),
                        gal_plain());
    tui_textedit_cursor(&s->te, &line, &col);
    tui_textedit_summary(s->buf, 40, summary, sizeof summary);
    gal_linef(c, rows - 2, TUI_STYLE_HINT, "line %d col %d of %d lines (%d wrapped rows), wrapped %d%s%s",
              line + 1, col + 1, tui_textedit_lines(&s->te), tui_textedit_wrap_rows(&s->te),
              tui_textedit_wrapped(&s->te), s->te.truncated ? ", LIMIT REACHED" : "", s->te.dirty ? ", changed" : "");
    gal_linef(c, rows - 1, TUI_STYLE_HINT, "tui_textedit_summary: \"%s\"", summary);
}

static const tui_statusline_hint g_te_hints[] = { { "PgUp/PgDn", "page", 3 }, { "ctrl-k", "kill", 3 } };

const gal_page gal_page_textedit = {
    "textedit", "Editing and forms", "textedit", "tui_textedit_render",
    "Multi-line editing: cursor, pages, wrapping, a full buffer, wide characters.",
    g_te_opts, 3, g_te_hints, 2, sizeof(te_state), te_setup, NULL, te_key, te_draw, NULL, NULL };

/* ── cmdline ─────────────────────────────────────────────────────────── */

typedef struct { tui_cmdline cl; } cl_state;

static int cmd_echo(void *user, const char *args, char *msg, size_t size) {
    (void)user;
    snprintf(msg, size, "%s", args[0] ? args : "(nothing to echo)");
    return 0;
}

static int cmd_sum(void *user, const char *args, char *msg, size_t size) {
    long total = 0;
    (void)user;
    for (const char *p = args; *p;) {
        char *end;
        long n = strtol(p, &end, 10);
        if (end == p) {
            snprintf(msg, size, "not a number: %.40s", p);
            return 1;
        }
        total += n;
        p = end;
        while (*p == ' ') p++;
    }
    snprintf(msg, size, "sum = %ld", total);
    return 0;
}

static int cmd_fail(void *user, const char *args, char *msg, size_t size) {
    (void)user;
    (void)args;
    snprintf(msg, size, "this command always fails");
    return 1;
}

static void cl_setup(void *st, const int *v) {
    cl_state *s = st;
    (void)v;
    tui_cmdline_init(&s->cl);
    tui_cmdline_register(&s->cl, "echo", "print the arguments", cmd_echo, NULL);
    tui_cmdline_register(&s->cl, "sum", "add the numbers given", cmd_sum, NULL);
    tui_cmdline_register(&s->cl, "fail", "always fails: an error message", cmd_fail, NULL);
}

static void cl_teardown(void *st) { tui_cmdline_free(&((cl_state *)st)->cl); }

static int cl_key(void *st, const tui_event *ev) {
    cl_state *s = st;
    return tui_cmdline_handle(&s->cl, ev) == TUI_CMDLINE_IGNORED ? GK_PASS : GK_USED;
}

static void cl_draw(void *st, tui_canvas c) {
    cl_state *s = st;
    int rows = tui_canvas_rows(c);
    gal_line(c, 0, "Press : to open the command line.  Registered commands:", gal_plain());
    for (int i = 0; i < tui_cmdline_count(&s->cl); i++)
        gal_linef(c, 2 + i, gal_plain(), "  %-6s %s", tui_cmdline_name(&s->cl, i), tui_cmdline_help(&s->cl, i));
    gal_line(c, 7, "Tab completes the name, Up and Down browse earlier lines,", TUI_STYLE_HINT);
    gal_line(c, 8, "Esc or Backspace on an empty line cancels.  Try: echo hi, sum 1 2 3, fail, nosuch", TUI_STYLE_HINT);
    tui_cmdline_render(&s->cl, tui_canvas_sub(c, tui_rect_make(rows - 1, 0, 1, tui_canvas_cols(c))));
}

static const tui_statusline_hint g_cl_hints[] = { { ":", "command line", 5 } };

const gal_page gal_page_cmdline = {
    "cmdline", "Editing and forms", "cmdline", "tui_cmdline_handle",
    "The ':' command line: registered commands, Tab, history, ok and error messages.",
    NULL, 0, g_cl_hints, 1, sizeof(cl_state), cl_setup, cl_teardown, cl_key, cl_draw, NULL, NULL };

/* ── fieldset ────────────────────────────────────────────────────────── */

typedef struct {
    tui_field       fields[5];
    tui_fieldset    fs;
    tui_dialog_form form;
    int             framed;
    char            name[48], to[96], long_value[200], wide[48];
    char            said[160];
} fs_state;

static const char *const g_fs_kinds[] = { "high", "normal", "low" };
static const char *const g_fs_look[] = { "plain fieldset", "form dialog", "form dialog with buttons" };
static const char *const g_fs_valid[] = { "none", "Name must not be empty" };
static const gal_option g_fs_opts[] = {
    { "frame", "tui_dialog_form_buttons", g_fs_look, 3 },
    { "validate", "tui_fieldset.validate", g_fs_valid, 2 } };

static int fs_validate(void *user, const tui_fieldset *f, char *err, size_t errsz) {
    (void)user;
    if (f->fields[0].edit.len > 0) return 0;
    snprintf(err, errsz, "Name: must not be empty");
    return -1;
}

static int fs_complete(void *user, int field, const char *token, tui_completion *out, int max) {
    static const char *const names[] = { "alice@example.org", "albert@example.org", "bob@example.net" };
    int n = 0;
    (void)user;
    (void)field;
    for (int i = 0; i < 3 && n < max && token[0]; i++)
        if (strncmp(names[i], token, strlen(token)) == 0) {
            out[n].text = names[i];
            out[n++].label = names[i];
        }
    return n;
}

static void fs_setup(void *st, const int *v) {
    fs_state *s = st;
    tui_field_text(&s->fields[0], "Name:", s->name, sizeof s->name, NULL);
    tui_field_text(&s->fields[1], "To (a, b):", s->to, sizeof s->to, NULL);
    s->fields[1].separators = ";,";
    s->fields[1].complete = fs_complete;
    tui_field_choice(&s->fields[2], "Priority:", g_fs_kinds, 3, 1);
    tui_field_text(&s->fields[3], "Long value:", s->long_value, sizeof s->long_value,
                   "a value much longer than the width of the field, so that it scrolls sideways");
    tui_field_text(&s->fields[4], "Wide:", s->wide, sizeof s->wide, "\xE4\xB8\xAD\xE6\x96\x87 \xC3\xA1\xC3\xA9");
    tui_fieldset_init(&s->fs, s->fields, 5);
    if (v[1]) s->fs.validate = fs_validate;
    s->framed = v[0] > 0;
    if (s->framed) {
        tui_dialog_form_init(&s->form, "Fieldset in a dialog", "Tab next  Enter OK  Esc cancel", &s->fs);
        if (v[0] == 2) tui_dialog_form_buttons(&s->form, 1, "OK", "Cancel");
    }
    snprintf(s->said, sizeof s->said, "Tab and shift-Tab move; Left and Right change the choice; type 'al' in To.");
}

static void fs_teardown(void *st) {
    fs_state *s = st;
    if (s->framed) tui_dialog_form_free(&s->form);
    tui_fieldset_free(&s->fs);
}

static int fs_key(void *st, const tui_event *ev) {
    fs_state *s = st;
    tui_dialog_state r = s->framed ? tui_dialog_form_handle(&s->form, ev) : tui_fieldset_handle(&s->fs, ev);
    if (r == TUI_DIALOG_OPEN) return GK_USED;
    snprintf(s->said, sizeof s->said, r == TUI_DIALOG_OK ? "OK: Name=\"%.40s\" Priority=%s" : "cancelled (Name=\"%.40s\" %s)",
             s->name, g_fs_kinds[s->fields[2].choice]);
    s->fs.state = TUI_DIALOG_OPEN;
    return r == TUI_DIALOG_CANCELLED ? GK_LEAVE : GK_USED;
}

static void fs_draw(void *st, tui_canvas c) {
    fs_state *s = st;
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    tui_canvas body = tui_canvas_sub(c, tui_rect_make(2, 0, tui_canvas_rows(c) - 2, tui_canvas_cols(c)));
    if (s->framed) tui_dialog_form_render(&s->form, body);
    else tui_fieldset_render(&s->fs, body);
}

static const tui_statusline_hint g_fs_hints[] = { { "Tab", "next field", 4 }, { "Enter", "OK", 4 } };

const gal_page gal_page_fieldset = {
    "fieldset", "Editing and forms", "fieldset", "tui_fieldset_render",
    "A form: text, choice, completion, long and wide values, validation, a dialog frame.",
    g_fs_opts, 2, g_fs_hints, 2, sizeof(fs_state), fs_setup, fs_teardown, fs_key, fs_draw, NULL, NULL };

/* ── settingdialog ───────────────────────────────────────────────────── */

typedef struct {
    tui_settingdialog d;
    int               open;
    char              value[64];
    char              said[160];
    int               digits_only;
    int               initial;
} sd_state;

static const char *const g_sd_valid[] = { "every value accepted", "digits only" };
static const char *const g_sd_initial[] = { "30", "empty", "not a number" };
static const gal_option g_sd_opts[] = {
    { "validation", "tui_settingdialog.validate", g_sd_valid, 2 },
    { "value", "tui_settingdialog_init", g_sd_initial, 3 } };

static int sd_validate(void *user, const char *value, char *err, size_t errsz) {
    (void)user;
    if (!value[0]) {
        snprintf(err, errsz, "A value is required.");
        return -1;
    }
    for (const char *p = value; *p; p++)
        if (!isdigit((unsigned char)*p)) {
            snprintf(err, errsz, "Only digits are allowed (seconds).");
            return -1;
        }
    return 0;
}

static void sd_open(sd_state *s) {
    static const char *const init[] = { "30", "", "abc" };
    s->value[0] = '\0';
    tui_settingdialog_init(&s->d, "Session timeout",
                           "How long a session may stay idle before it is closed.\n\nThe value is kept "
                           "until the next restart.", "Allowed: 1 .. 3600 seconds", s->value, sizeof s->value,
                           init[s->initial]);
    if (s->digits_only) s->d.validate = sd_validate;
    s->open = 1;
}

static void sd_setup(void *st, const int *v) {
    sd_state *s = st;
    s->digits_only = v[0];
    s->initial = v[1];
    snprintf(s->said, sizeof s->said, "Enter opens the dialog.");
    sd_open(s);
}

static void sd_teardown(void *st) {
    sd_state *s = st;
    if (s->open) tui_settingdialog_free(&s->d);
}

static int sd_key(void *st, const tui_event *ev) {
    sd_state *s = st;
    if (!s->open) {
        if (gal_is_key(ev, TUI_KEY_ENTER)) sd_open(s);
        else return GK_PASS;
        return GK_USED;
    }
    tui_dialog_state r = tui_settingdialog_handle(&s->d, ev);
    if (r == TUI_DIALOG_OPEN) return GK_USED;
    snprintf(s->said, sizeof s->said, r == TUI_DIALOG_OK ? "OK: the value is \"%.60s\"" : "Cancelled: the old value stays",
             s->value);
    tui_settingdialog_free(&s->d);
    s->open = 0;
    return GK_USED;
}

static void sd_draw(void *st, tui_canvas c) {
    sd_state *s = st;
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    if (!s->open) gal_line(c, 2, "Enter opens the dialog again; Esc goes back to the tree.", TUI_STYLE_HINT);
    else tui_settingdialog_render(&s->d, c);
}

static const tui_statusline_hint g_sd_hints[] = { { "Tab", "buttons", 4 }, { "Enter", "OK", 4 } };

const gal_page gal_page_settingdialog = {
    "settingdialog", "Editing and forms", "settingdialog", "tui_settingdialog_render",
    "Editing one setting: description, hint, OK and Cancel, a refused value.",
    g_sd_opts, 2, g_sd_hints, 2, sizeof(sd_state), sd_setup, sd_teardown, sd_key, sd_draw, NULL, NULL };
