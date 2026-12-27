/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-27 */
/* tuikit-gallery: the pages of the dialogs (dialog, yesno, filechooser) and the action menu. */

#include "gallery.h"

#include <stdio.h>
#include <string.h>

/* ── dialog ──────────────────────────────────────────────────────────── */

typedef struct {
    tui_dialog d;
    int        open;
    int        kind;
    char       text[64];
    char       said[200];
} dl_state;

static const char *const g_dl_kinds[] = { "message", "confirm (default yes)", "confirm (default no)", "prompt",
                                          "password", "menu", "checklist", "help", "text", "text, styled" };
static const gal_option g_dl_opts[] = { { "kind", "tui_dialog_message..text", g_dl_kinds, 10 } };

static const char *const g_dl_items[] = { "Work", "Personal", "Urgent", "A rather long label \xE4\xB8\xAD\xE6\x96\x87" };
static const char *const g_dl_pairs[] = { "j, k", "move", "Enter", "choose", "Esc", "cancel", "/", "search" };
static const char g_dl_long[] =
    "\x1b[1mStyled\x1b[0m text in a dialog, scrollable with a scroll bar. The words are wrapped at the width "
    "of the box.\n\nLine 3\nLine 4\nLine 5\nLine 6\nLine 7\nLine 8\nLine 9\nLine 10\nLine 11\nLine 12\nLine 13\n"
    "Line 14\nLine 15\nLine 16\nLine 17\nLine 18\nLine 19\nLine 20";

static void dl_open(dl_state *s) {
    static const unsigned char ticked[] = { 1, 0, 1, 0 };
    tui_dialog *d = &s->d;
    s->text[0] = '\0';
    switch (s->kind) {
    case 0: tui_dialog_message(d, "Message", "A message and an OK button.\nIt may hold several lines."); break;
    case 1: tui_dialog_confirm(d, "Confirm", "Throw away what was typed?", 1); break;
    case 2: tui_dialog_confirm(d, "Confirm", "Delete the item? It cannot be undone.", 0); break;
    case 3: tui_dialog_prompt(d, "Prompt", "Subject contains:", s->text, sizeof s->text, "initial"); break;
    case 4: tui_dialog_password(d, "Password", "Passphrase:", s->text, sizeof s->text); break;
    case 5: tui_dialog_menu(d, "Menu", g_dl_items, 4, 1); break;
    case 6: tui_dialog_checklist(d, "Checklist", g_dl_items, 4, ticked, 0); break;
    case 7: tui_dialog_help(d, "Help", g_dl_pairs, 4); break;
    case 8: tui_dialog_text(d, "Text", g_dl_long); break;
    default: tui_dialog_text_styled(d, "Styled text", g_dl_long); break;
    }
    if (s->kind == 8) tui_dialog_set_text(d, "Text replaced by tui_dialog_set_text().\n\nLine 3\nLine 4\nLine 5\n"
                                              "Line 6\nLine 7\nLine 8\nLine 9\nLine 10\nLine 11\nLine 12\nLine 13\nLine 14");
    s->open = 1;
}

static void dl_setup(void *st, const int *v) {
    dl_state *s = st;
    s->kind = v[0];
    snprintf(s->said, sizeof s->said, "Open.");
    dl_open(s);
}

static void dl_teardown(void *st) {
    dl_state *s = st;
    if (s->open) tui_dialog_free(&s->d);
}

static void dl_result(dl_state *s, tui_dialog_state r) {
    char ticks[16] = "";
    for (int i = 0; s->kind == 6 && i < 4; i++) strcat(ticks, tui_dialog_is_checked(&s->d, i) ? "x" : "-");
    snprintf(s->said, sizeof s->said, "%s: answer=%d%s%s%s", r == TUI_DIALOG_OK ? "OK" : "cancelled",
             s->d.answer, s->kind == 3 ? " text=" : "", s->kind == 3 ? s->text : "",
             s->kind == 6 ? ticks : "");
    if (s->kind == 4) snprintf(s->said + strlen(s->said), sizeof s->said - strlen(s->said), " (%zu characters)", strlen(s->text));
}

static int dl_key(void *st, const tui_event *ev) {
    dl_state *s = st;
    if (!s->open) {
        if (!gal_is_key(ev, TUI_KEY_ENTER)) return GK_PASS;
        dl_open(s);
        return GK_USED;
    }
    tui_dialog_state r = tui_dialog_handle(&s->d, ev);
    if (r == TUI_DIALOG_OPEN) return GK_USED;
    dl_result(s, r);
    tui_dialog_free(&s->d);
    s->open = 0;
    return GK_USED;
}

static void dl_draw(void *st, tui_canvas c) {
    dl_state *s = st;
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    if (!s->open) gal_line(c, 2, "Enter opens it again; Esc goes back to the tree.", TUI_STYLE_HINT);
    else tui_dialog_render(&s->d, c);
}

static const tui_statusline_hint g_dl_hints[] = { { "Tab", "button", 4 }, { "Space", "tick", 3 } };

const gal_page gal_page_dialog = {
    "dialog", "Dialogs", "dialog", "tui_dialog_render",
    "Every kind of dialog: message, confirm, prompt, password, menu, checklist, help, text.",
    g_dl_opts, 1, g_dl_hints, 2, sizeof(dl_state), dl_setup, dl_teardown, dl_key, dl_draw, NULL, NULL };

/* ── yesno ───────────────────────────────────────────────────────────── */

typedef struct { tui_yesno yn; int asked; } yn_state;

static void yn_setup(void *st, const int *v) {
    yn_state *s = st;
    static const char *const texts[] = { "Continue?", "Overwrite /etc/hosts and restart every service on all hosts?" };
    tui_yesno_init(&s->yn, texts[v[0]]);
}

static const char *const g_yn_texts[] = { "short", "long" };
static const gal_option g_yn_opts[] = { { "question", "tui_yesno_init", g_yn_texts, 2 } };

static int yn_key(void *st, const tui_event *ev) {
    yn_state *s = st;
    if (tui_yesno_get(&s->yn) != TUI_YESNO_OPEN) {
        if (gal_is_key(ev, TUI_KEY_ESC)) return GK_LEAVE;
        tui_yesno_init(&s->yn, "Continue?");
        return GK_USED;
    }
    tui_yesno_handle(&s->yn, ev);
    s->asked++;
    return GK_USED;
}

static void yn_draw(void *st, tui_canvas c) {
    yn_state *s = st;
    static const char *const names[] = { "waiting for a key", "YES (y or Y)", "NO (any other key, Esc too)",
                                          "INTERRUPT (ctrl-c)" };
    char line[128];
    tui_yesno_format(&s->yn, 60, line, sizeof line);
    tui_yesno_render(&s->yn, c, 2);
    gal_linef(c, 4, TUI_STYLE_OK, "result: %s", names[tui_yesno_get(&s->yn)]);
    gal_linef(c, 6, TUI_STYLE_HINT, "answered %d time(s); after an answer any key asks again, Esc goes back", s->asked);
    gal_linef(c, 7, TUI_STYLE_HINT, "tui_yesno_format: \"%s\"", line);
}

static const tui_statusline_hint g_yn_hints[] = { { "y", "yes", 4 } };

const gal_page gal_page_yesno = {
    "yesno", "Dialogs", "yesno", "tui_yesno_render",
    "A one-line question answered by one key: y is yes, anything else no.",
    g_yn_opts, 1, g_yn_hints, 1, sizeof(yn_state), yn_setup, NULL, yn_key, yn_draw, NULL, NULL };

/* ── filechooser ─────────────────────────────────────────────────────── */

typedef struct {
    tui_filechooser fc;
    int             open, mode, hidden;
    const char     *filter;
    char            said[700];
} fc_state;

static const char *const g_fc_modes[] = { "open a file", "choose a directory", "save as" };
static const char *const g_fc_hidden[] = { "hidden names off", "hidden names shown" };
static const char *const g_fc_filter[] = { "every file", "*.h only" };
static const gal_option g_fc_opts[] = {
    { "mode", "tui_filechooser_open", g_fc_modes, 3 },
    { "hidden", "tui_filechooser_set_hidden", g_fc_hidden, 2 },
    { "filter", "tui_filechooser_open filter", g_fc_filter, 2 } };

static void fc_open(fc_state *s) {
    s->open = tui_filechooser_open(&s->fc, NULL, (tui_fc_mode)s->mode, "/usr/include", s->filter) == 0;
    if (s->open) tui_filechooser_set_hidden(&s->fc, s->hidden);
}

static void fc_setup(void *st, const int *v) {
    fc_state *s = st;
    s->mode = v[0];
    s->hidden = v[1];
    s->filter = v[2] ? "*.h" : NULL;
    snprintf(s->said, sizeof s->said, "Open.");
    fc_open(s);
}

static void fc_teardown(void *st) {
    fc_state *s = st;
    if (s->open) tui_filechooser_free(&s->fc);
}

static int fc_key(void *st, const tui_event *ev) {
    fc_state *s = st;
    if (!s->open) {
        if (!gal_is_key(ev, TUI_KEY_ENTER)) return GK_PASS;
        fc_open(s);
        return GK_USED;
    }
    tui_fc_state r = tui_filechooser_handle(&s->fc, ev);
    if (r == TUI_FC_ACTIVE) return GK_USED;
    if (r == TUI_FC_OK) snprintf(s->said, sizeof s->said, "chosen: %.600s", s->fc.path);
    else snprintf(s->said, sizeof s->said, "cancelled");
    tui_filechooser_free(&s->fc);
    s->open = 0;
    return GK_USED;
}

static void fc_draw(void *st, tui_canvas c) {
    fc_state *s = st;
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    if (!s->open) gal_line(c, 2, "Enter opens it again; Esc goes back to the tree.", TUI_STYLE_HINT);
    else {
        tui_filechooser_render(&s->fc, c);
        gal_linef(c, tui_canvas_rows(c) - 1, TUI_STYLE_HINT, "directory %.60s%s", tui_filechooser_dir(&s->fc),
                  tui_filechooser_loading(&s->fc) ? " (reading...)" : "");
    }
}

static int fc_watch(const void *st) {
    const fc_state *s = st;
    return s->open ? s->fc.notify_fd : -1;
}

static void fc_ready(void *st) {
    fc_state *s = st;
    if (s->open) tui_filechooser_poll(&s->fc);
}

static const tui_statusline_hint g_fc_hints[] = { { "Tab", "complete", 4 }, { "alt-h", "hidden", 3 } };

const gal_page gal_page_filechooser = {
    "filechooser", "Dialogs", "filechooser", "tui_filechooser_render",
    "Open a file, choose a directory, save as: the path field, the list, a filter.",
    g_fc_opts, 3, g_fc_hints, 2, sizeof(fc_state), fc_setup, fc_teardown, fc_key, fc_draw, fc_watch, fc_ready };

/* ── actions: the key table and the action menu ──────────────────────── */

enum { A_MENU = 1, A_NEW, A_STAR, A_DELETE, A_RESTART, A_ROTATE };

static const tui_keyentry g_ac_keys[] = {
    { NULL, TUI_KC_MENU, TUI_VERB_NONE, "Action menu", NULL, TUI_ACT_HARMLESS, 0, NULL, A_MENU },
    { "items", TUI_KC_NEW, TUI_VERB_NEW, "New item", "creates an item", TUI_ACT_ROUTINE, 0, NULL, A_NEW },
    { "items", TUI_KC_STAR, TUI_VERB_STAR, "Star", "toggle the star", TUI_ACT_ROUTINE, 0, NULL, A_STAR },
    { "items", TUI_KC_DELETE_D, TUI_VERB_DELETE, "Delete", "removes the item", TUI_ACT_SERIOUS, 1,
      "Delete %s? It cannot be undone.", A_DELETE },
    { "items", TUI_KC_NONE, TUI_VERB_NONE, "Restart service", "starts a process", TUI_ACT_SERIOUS, 0,
      "Restart the service of %s?", A_RESTART },
    { "items", TUI_KC_NONE, TUI_VERB_NONE, "Rotate secret", NULL, TUI_ACT_RARE, 0, NULL, A_ROTATE },
};
#define N_AC_KEYS ((int)(sizeof g_ac_keys / sizeof g_ac_keys[0]))

typedef struct {
    tui_keytable   table;
    tui_actionmenu menu;
    tui_keyhelp    help;
    int            menu_open, help_open, quick;
    tui_nav        nav;
    char           said[200];
} ac_state;

static const char *const g_ac_quick[] = { "letters assigned by the library", "letters given by the program" };
static const gal_option g_ac_opts[] = { { "quick keys", "tui_actionmenu_open_keys", g_ac_quick, 2 } };

static void ac_setup(void *st, const int *v) {
    ac_state *s = st;
    char why[160];
    s->quick = v[0];
    if (tui_keytable_init(&s->table, g_ac_keys, N_AC_KEYS, why, sizeof why) != 0)
        snprintf(s->said, sizeof s->said, "key table refused: %s", why);
    else snprintf(s->said, sizeof s->said, "- opens the menu; n, *, d are direct keys; ? lists the keys.");
}

static void ac_teardown(void *st) {
    ac_state *s = st;
    if (s->menu_open) tui_actionmenu_free(&s->menu);
    if (s->help_open) tui_keyhelp_free(&s->help);
}

static void ac_open_menu(ac_state *s) {
    char given[N_AC_KEYS + 1];
    memset(given, ' ', N_AC_KEYS);
    given[N_AC_KEYS] = '\0';
    given[3] = 'x';
    int rc = s->quick ? tui_actionmenu_open_keys(&s->menu, &s->table, "items", "item 7", given)
                      : tui_actionmenu_open(&s->menu, &s->table, "items", "item 7");
    s->menu_open = rc == 0;
}

static void ac_chosen(ac_state *s, int entry) {
    snprintf(s->said, sizeof s->said, "chosen: %s (class %d%s)", g_ac_keys[entry].action,
             (int)g_ac_keys[entry].cls, g_ac_keys[entry].confirm ? ", confirmed" : "");
}

static int ac_menu_key(ac_state *s, const tui_event *ev) {
    tui_action_state r = tui_actionmenu_handle(&s->menu, ev);
    if (r == TUI_ACTION_OPEN) return GK_USED;
    if (r == TUI_ACTION_CHOSEN) ac_chosen(s, s->menu.entry);
    else snprintf(s->said, sizeof s->said, "the menu was cancelled");
    tui_actionmenu_free(&s->menu);
    s->menu_open = 0;
    return GK_USED;
}

static int ac_direct(ac_state *s, int entry) {
    if (g_ac_keys[entry].cls != TUI_ACT_SERIOUS) {
        ac_chosen(s, entry);
        return GK_USED;
    }
    s->menu_open = tui_actionmenu_run(&s->menu, &s->table, entry, "item 7") == 0;
    return GK_USED;
}

static int ac_key(void *st, const tui_event *ev) {
    ac_state *s = st;
    s->nav = tui_nav_key(ev, 1);
    if (s->help_open) {
        if (tui_dialog_handle(&s->help.dialog, ev) != TUI_DIALOG_OPEN) {
            tui_keyhelp_free(&s->help);
            s->help_open = 0;
        }
        return GK_USED;
    }
    if (s->menu_open) return ac_menu_key(s, ev);
    if (gal_is_char(ev, '?')) {
        s->help_open = tui_keyhelp_open(&s->help, &s->table, "items", "Keys of the items view") == 0;
        return GK_USED;
    }
    int entry = tui_keytable_find(&s->table, "items", ev);
    if (entry < 0) return GK_PASS;
    if (g_ac_keys[entry].id == A_MENU) {
        ac_open_menu(s);
        return GK_USED;
    }
    return ac_direct(s, entry);
}

static void ac_draw(void *st, tui_canvas c) {
    ac_state *s = st;
    char name[32];
    gal_line(c, 0, s->said, TUI_STYLE_OK);
    gal_line(c, 2, "The key table: direct keys, registry verbs, classes of action.", gal_plain());
    for (int i = 0; i < N_AC_KEYS; i++) {
        if (!g_ac_keys[i].key || tui_keycode_name(g_ac_keys[i].key, name, sizeof name) < 0) snprintf(name, sizeof name, "(menu only)");
        gal_linef(c, 3 + i, gal_plain(), "  %-12s %-16s class %d%s", name, g_ac_keys[i].action, (int)g_ac_keys[i].cls,
                  g_ac_keys[i].irreversible ? ", irreversible: asks first" : "");
    }
    gal_linef(c, 10, TUI_STYLE_HINT, "tui_registry_verb('d') = %d, tui_key_reserved('q') = %d",
              (int)tui_registry_verb('d'), tui_key_reserved('q'));
    gal_linef(c, 11, TUI_STYLE_HINT, "last key: tui_nav_key = %s",
              s->nav == TUI_NAV_BACK ? "BACK" : (s->nav == TUI_NAV_QUIT ? "QUIT" : "NONE"));
    if (s->menu_open) tui_actionmenu_render(&s->menu, c);
    if (s->help_open) tui_dialog_render(&s->help.dialog, c);
}

static const tui_statusline_hint g_ac_hints[] = {
    { "-", "action menu", 5 }, { "n", "new", 3 }, { "*", "star", 3 }, { "d", "delete", 4 } };

const gal_page gal_page_actions = {
    "actions", "Menus and bars", "action menu", "tui_actionmenu_open",
    "The key table, the '-' action menu with quick keys, confirmations, the key help.",
    g_ac_opts, 1, g_ac_hints, 4, sizeof(ac_state), ac_setup, ac_teardown, ac_key, ac_draw, NULL, NULL };
