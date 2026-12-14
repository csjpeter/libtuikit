/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-15 */
/* Unit tests of tui_filechooser. */

/*
 * Unit tests of tui_filechooser: the list and its order, the field and the
 * list following each other, going into and out of directories, the three
 * modes, completion, the hidden toggle and the filter, a read held on its
 * thread, the failure paths, and what is drawn -- rendered, fed to
 * libptytest's emulator, compared cell by cell.  The chooser gets the
 * suite's own source (TUI-166): the test tree read at once, without a
 * thread, a home and a working directory the test sets, the time in UTC.
 * The real source, tui__fc_disk, is tested on its own.
 */

#include "fc_tree.h"
#include "faults.h"
#include "test_helpers.h"
#include "tuikit/filechooser.h"
#include "wait.h"
#include "../../src/fcsource.h"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <pwd.h>
#include <poll.h>

int g_tests_run = 0;
int g_tests_failed = 0;

static char g_root[256];

static void make_tree(void) {
    snprintf(g_root, sizeof g_root, "%s/fc-unit-%d", TUIKIT_TEST_TMPDIR, (int)getpid());
    fc_tree_make(g_root);
}

/* ── The suite's source: a fake of tui__fc_disk ──────────────────────── */

typedef struct {
    const char     *home;       /* the caller's own home; NULL: none */
    const char     *cwd;        /* the working directory; NULL: none */
    int             list_err;   /* not 0: every listing fails with it */
    int             time_fails; /* the local time cannot be told */
    int             held;       /* a reader thread waits while it is set */
    pthread_mutex_t mu;
    pthread_cond_t  go;
} Fake;

static Fake g_fake = { NULL, NULL, 0, 0, 0, PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER };

/* The listing of the test tree on disk, after the test let a held read go. */
static int fake_list(void *ctx, const char *dir, tui__fc_entry **ent, int *n) {
    Fake *fk = ctx;
    pthread_mutex_lock(&fk->mu);
    while (fk->held) pthread_cond_wait(&fk->go, &fk->mu);
    int err = fk->list_err;
    pthread_mutex_unlock(&fk->mu);
    if (!err) return tui__fc_disk.list(NULL, dir, ent, n);
    *ent = NULL;
    *n = 0;
    return err;
}

static int put(const char *what, char *out, size_t cap) {
    return what && (size_t)snprintf(out, cap, "%s", what) < cap ? 0 : -1;
}

static int fake_cwd(void *ctx, char *out, size_t cap) {
    return put(((Fake *)ctx)->cwd, out, cap);
}

/* The caller's own home is the test's; "root" has one of its own. */
static int fake_home(void *ctx, const char *user, char *out, size_t cap) {
    if (!*user) return put(((Fake *)ctx)->home, out, cap);
    return put(strcmp(user, "root") == 0 ? "/root-of-the-fake" : NULL, out, cap);
}

static int fake_time(void *ctx, time_t t, struct tm *out) {
    if (((Fake *)ctx)->time_fails) return -1;
    return gmtime_r(&t, out) ? 0 : -1;
}

static void hold(int on) {
    pthread_mutex_lock(&g_fake.mu);
    g_fake.held = on;
    pthread_cond_broadcast(&g_fake.go);
    pthread_mutex_unlock(&g_fake.mu);
}

static void fake_reset(void) {
    hold(0);
    g_fake.home = g_root;
    g_fake.cwd = g_root;
    g_fake.list_err = 0;
    g_fake.time_fails = 0;
}

/* tui_filechooser_open() with the suite's source: at once, or on a thread. */
static int open_fake(tui_filechooser *fc, tui__fc_open_args a, int threaded) {
    tui__fc_source src = { fake_list, fake_cwd, fake_home, fake_time, &g_fake, threaded };
    a.source = &src;
    return tui__filechooser_open_from(fc, &a);
}

static tui__fc_open_args args(tui_fc_mode mode, const char *start) {
    return (tui__fc_open_args){ NULL, mode, start, NULL, NULL };
}

static void drop_tree(void) {
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s/fc-unit-%d'", TUIKIT_TEST_TMPDIR, (int)getpid());
    if (system(cmd) != 0) fprintf(stderr, "cannot remove the test tree\n");
}

static tui_fc_state send(tui_filechooser *fc, const char *keys) {
    tui_decoder dec;
    tui_decoder_init(&dec);
    tui_decoder_feed(&dec, keys, strlen(keys));
    tui_event ev;
    tui_fc_state st = fc->state;
    while (tui_decoder_next(&dec, &ev)) st = tui_filechooser_handle(fc, &ev);
    if (tui_decoder_timeout(&dec, &ev)) st = tui_filechooser_handle(fc, &ev);
    tui_decoder_free(&dec);
    return st;
}

static int read_taken_in(void *arg) {
    tui_filechooser *fc = arg;
    tui_filechooser_poll(fc);
    return !tui_filechooser_loading(fc);
}

/* Waits (at most 5 s) until the read in progress on a thread has been taken in. */
static int settle(tui_filechooser *fc) {
    return test_wait_for(read_taken_in, fc, 5000) == 0;
}

static int no_thread_running(void *unused) {
    (void)unused;
    return fault_threads_running() == 0;
}

/* Waits (at most 5 s) until every reader thread has returned: a detached
 * read outlives its dialog, and must not meet the next test's faults. */
static int threads_ended(void) {
    return test_wait_for(no_thread_running, NULL, 5000) == 0;
}

/* Opens at @p sub of the tree (NULL: its root) with the suite's source:
 * the listing is there when it returns. */
static int open_at(tui_filechooser *fc, tui_fc_mode mode, const char *sub, const char *filter) {
    char dir[300];
    snprintf(dir, sizeof dir, "%s%s%s", g_root, sub ? "/" : "", sub ? sub : "");
    tui__fc_open_args a = args(mode, dir);
    a.filter = filter;
    return open_fake(fc, a, 0);
}

typedef struct {
    tui_screen *scr;
    tui_buf     buf;
    PtySession *s;
} Fx;

static int fx_open(Fx *f, int rows, int cols) {
    f->scr = tui_screen_new(rows, cols);
    tui_screen_set_colors(f->scr, 256);   /* the depth the pictures are drawn for, not $TERM */
    tui_screen_set_no_color(f->scr, 0);
    tui_buf_init(&f->buf);
    f->s = pty_open(cols, rows);
    return (f->scr && f->s) ? 0 : -1;
}

static void fx_draw(Fx *f, tui_filechooser *fc) {
    tui_canvas all = tui_canvas_of(f->scr);
    tui_canvas_clear(all, TUI_STYLE_DEFAULT);
    tui_filechooser_render(fc, all);
    tui_buf_reset(&f->buf);
    tui_screen_render(f->scr, &f->buf);
    pty_feed(f->s, f->buf.data, f->buf.len);
}

static void fx_close(Fx *f) {
    tui_screen_free(f->scr);
    tui_buf_free(&f->buf);
    if (f->s) pty_close(f->s);
}

/* The text of screen row @p r. */
static const char *row(Fx *f, int r) {
    static char bufs[4][256];
    static int n;
    char *b = bufs[n++ & 3];
    pty_row_text(f->s, r, b, 256);
    return b;
}

/* The row of the list (screen row 5 is the first) that carries the '>' marker. */
static int marked_row(Fx *f, int rows) {
    for (int r = 5; r < rows; r++)
        if (strstr(row(f, r), "│ > ")) return r;
    return -1;
}

static int has(const char *hay, const char *needle) { return strstr(hay, needle) != NULL; }

/* The field scrolls to keep the cursor in view, so a long path shows its end:
 * is the last 50 columns of @p path in @p hay? */
static int has_end(const char *hay, const char *path) {
    size_t n = strlen(path);
    return strstr(hay, n > 50 ? path + n - 50 : path) != NULL;
}

/* ── The list ────────────────────────────────────────────────────────── */

static void test_list_order_and_columns(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open and read");
    char want[300];
    snprintf(want, sizeof want, "%s/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "the directory, with a trailing slash");
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "active");
    ASSERT(fc.notify_fd >= 0, "a notify descriptor");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 2), "Open file"), "the default title");
    snprintf(want, sizeof want, "%s/", g_root);
    ASSERT(has_end(row(&f, 3), want), "the field shows the directory");
    ASSERT(has(row(&f, 4), "6 entries"), "the count (hidden ones not counted)");
    const char *const names[] = { "../", "alpha/", "beta/", "zlink/", "a.txt", "b.eml", "C.TXT" };
    for (int i = 0; i < 7; i++) {
        char msg[64];
        snprintf(msg, sizeof msg, "row %d is %s", i, names[i]);
        ASSERT(has(row(&f, 5 + i), names[i]), msg);
    }
    ASSERT(!has(row(&f, 5), "2026"), "the '..' row has no date");
    ASSERT(has(row(&f, 6), "2026-01-02 03:04"), "a directory has its date");
    ASSERT(!has(row(&f, 6), "B"), "and no size");
    ASSERT(has(row(&f, 9), "    3B 2026-01-02 03:04"), "bytes, right-aligned in six columns");
    ASSERT(has(row(&f, 10), "  2.0K 2026-01-02 03:04"), "kilobytes with a decimal");
    ASSERT(has(row(&f, 11), "  5.0M 2026-01-02 03:04"), "megabytes");
    ASSERT(!has(row(&f, 12), "alpha"), "nothing else is listed");
    ASSERT(!has(row(&f, 5), ".dots") && !has(row(&f, 6), ".dots"), "hidden names are not listed");
    ASSERT_EQ_INT(marked_row(&f, 24), 5, "the first row is selected");
    fx_close(&f);
    tui_filechooser_free(&fc);
    ASSERT(fc.priv == NULL, "freed");
    tui_filechooser_free(&fc);
    tui_filechooser_free(NULL);
}

/* The selection is a dark background with a '>' in the first column. */
static void test_selection_colours(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    send(&fc, "\x1b[B");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT_EQ_STR(pty_cell_text(f.s, 6, 4), ">", "the marker");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 6, 8), PTY_COLOR_IDX(17), "the row has the selection's dark blue");
    ASSERT_EQ_INT(pty_cell_bg(f.s, 7, 8), PTY_BG_DEFAULT, "another row has the terminal's own");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 2, 6) != 0, 1, "the title is in the frame's colour");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

/* ── The field and the list follow each other ────────────────────────── */

static void test_field_follows_rows(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    char want[320];
    send(&fc, "\x1b[B");                       /* alpha/ */
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT(has_end(row(&f, 3), want), "Down: the field shows the path of the row");
    ASSERT_EQ_INT(marked_row(&f, 24), 6, "and the row is marked");
    send(&fc, "\x1b[B\x1b[B\x1b[B");           /* beta, zlink, a.txt */
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/a.txt", g_root);
    ASSERT(has_end(row(&f, 3), want), "a file: no trailing slash");
    send(&fc, "\x1b[F");                       /* End */
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/C.TXT", g_root);
    ASSERT(has_end(row(&f, 3), want), "End: the last row");
    send(&fc, "\x1b[A");
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/b.eml", g_root);
    ASSERT(has_end(row(&f, 3), want), "Up");
    send(&fc, "\x1b[H");                       /* Home */
    fx_draw(&f, &fc);
    ASSERT(!has(row(&f, 3), "fc-unit"), "its path is the parent directory");
    send(&fc, "\x1b[6~\x1b[5~");               /* PgDn, PgUp */
    fx_draw(&f, &fc);
    ASSERT_EQ_INT(marked_row(&f, 24), 5, "PgDn then PgUp are back at the top");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

static void test_typing_selects_and_changes_directory(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "b");
    fx_draw(&f, &fc);
    ASSERT_EQ_INT(marked_row(&f, 24), 7, "typing 'b' selects the first name that starts with it");
    ASSERT(has(row(&f, 7), "beta/"), "beta");
    send(&fc, "\x1b[3~");                      /* Delete at the end: nothing */
    send(&fc, "zzz");
    fx_draw(&f, &fc);
    ASSERT_EQ_INT(marked_row(&f, 24), 7, "no match: the selection stays");
    send(&fc, "\x7f\x7f\x7f\x7f");             /* Backspace x4: the leaf is gone, then 'b' */
    send(&fc, "alpha/");
    char want[320];
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "typing a slash shows that directory");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 6), "inner.txt"), "its entries");
    ASSERT(has(row(&f, 4), "1 entry"), "singular");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

/* ── Directories ─────────────────────────────────────────────────────── */

static void test_enter_directory_and_backspace_up(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "\x1b[B");                       /* alpha/ */
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "Enter on a directory goes into it");
    char want[320];
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "now in alpha");
    fx_draw(&f, &fc);
    ASSERT(has_end(row(&f, 3), want), "the field shows it");
    ASSERT(has(row(&f, 5), "../") && has(row(&f, 6), "inner.txt"), "its list");
    send(&fc, "\x7f");                         /* Backspace: up */
    snprintf(want, sizeof want, "%s/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "Backspace goes up");
    fx_draw(&f, &fc);
    ASSERT_EQ_INT(marked_row(&f, 24), 6, "and stands on the directory it came out of");
    ASSERT(has(row(&f, 6), "alpha/"), "alpha");
    send(&fc, "x\x7f");                        /* a typed name: Backspace deletes */
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "Backspace after a typed name edits it");
    send(&fc, "\x1b[A\r");                     /* the '..' row, Enter */
    ASSERT(strcmp(tui_filechooser_dir(&fc), want) != 0, "the '..' row goes up");
    snprintf(want, sizeof want, "%s/", g_root);
    fx_close(&f);
    tui_filechooser_free(&fc);

    /* At the root there is no '..' and Backspace stays. */
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, "/"), 0), 0, "open at /");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/", "root");
    send(&fc, "\x7f");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/", "Backspace at the root stays");
    tui_filechooser_free(&fc);

    /* A symbolic link to a directory is a directory. */
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    send(&fc, "zlink\r");
    ASSERT(has(tui_filechooser_dir(&fc), "zlink/"), "a link to a directory is entered");
    tui_filechooser_free(&fc);
}

static void test_dotdot_typed(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "alpha", NULL), 0, "open");
    send(&fc, "../beta");
    send(&fc, "\r");
    char want[320];
    snprintf(want, sizeof want, "%s/beta/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "a typed relative path with .. is resolved");
    tui_filechooser_free(&fc);
}

/* ── The three modes ─────────────────────────────────────────────────── */

static void test_open_mode(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    send(&fc, "\x1b[F\x1b[A");                 /* b.eml */
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "Enter on a file chooses it");
    char want[320];
    snprintf(want, sizeof want, "%s/b.eml", g_root);
    ASSERT_EQ_STR(fc.path, want, "the path");
    ASSERT_EQ_INT(send(&fc, "x"), TUI_FC_OK, "closed stays closed");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open again");
    send(&fc, "a.txt");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "a typed name");
    snprintf(want, sizeof want, "%s/a.txt", g_root);
    ASSERT_EQ_STR(fc.path, want, "the typed file");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "beta", NULL), 0, "open in beta");
    send(&fc, "../a.txt");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "a typed path in another directory");
    ASSERT_EQ_STR(fc.path, want, "resolved to the same file");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open again");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "nothing");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "a name that does not exist is refused");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "no such file: nothing"), "the refusal is shown");
    ASSERT_EQ_INT(pty_cell_fg(f.s, 4, 4) != 0, 1, "in the error colour");
    send(&fc, "x");
    fx_draw(&f, &fc);
    ASSERT(!has(row(&f, 4), "no such file"), "and clears on the next key");
    send(&fc, "\x15\r");                       /* Ctrl-U, Enter on an empty field */
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "an empty field chooses nothing");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

static void test_dir_mode(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_DIR, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 2), "Choose directory"), "title");
    ASSERT(has(row(&f, 5), "./"), "the first row is this directory");
    ASSERT(has(row(&f, 6), "../") && has(row(&f, 7), "alpha/"), "then '..' and the directories");
    ASSERT(!has(row(&f, 10), "a.txt") && !has(row(&f, 9), "a.txt") && !has(row(&f, 8), "a.txt"),
           "no files");
    ASSERT(has(row(&f, 4), "3 entries"), "alpha, beta, zlink");
    send(&fc, "\x1b[B\x1b[B\x1b[B");           /* alpha: the field */
    send(&fc, "\x1b[A\x1b[A\x1b[A");           /* back to "." */
    char want[320];
    snprintf(want, sizeof want, "%s/", g_root);
    fx_draw(&f, &fc);
    ASSERT(has_end(row(&f, 3), want), "'.' shows the directory itself");
    send(&fc, "\x1b[B\x1b[B\r");               /* alpha: go in */
    snprintf(want, sizeof want, "%s/alpha", g_root);
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "Enter on the directory shown chooses it");
    ASSERT_EQ_STR(fc.path, want, "without a trailing slash");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_DIR, NULL, NULL), 0, "open again");
    send(&fc, "a.txt\r");
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "a file is not a directory");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "not a directory") || has(row(&f, 4), "no such directory"), "refused");
    send(&fc, "\x15nope\r");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "no such directory: "), "a missing directory");
    fx_close(&f);
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_DIR, "/"), 0), 0, "root");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "the root can be chosen");
    ASSERT_EQ_STR(fc.path, "/", "as /");
    tui_filechooser_free(&fc);
}

static void test_save_mode(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 2), "Save as"), "title");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "the directory alone is not a name");
    send(&fc, "new.txt");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "a new name is chosen at once");
    char want[320];
    snprintf(want, sizeof want, "%s/new.txt", g_root);
    ASSERT_EQ_STR(fc.path, want, "path");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open again");
    send(&fc, "a.txt");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "an existing file asks first");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "Replace file");
    ASSERT_SCREEN_CONTAINS(f.s, "a.txt exists.");
    ASSERT_SCREEN_CONTAINS(f.s, "[ Yes ]");
    ASSERT_EQ_INT(send(&fc, "x"), TUI_FC_ACTIVE, "other keys leave the question open");
    ASSERT_EQ_INT(send(&fc, "n"), TUI_FC_ACTIVE, "No goes back to the chooser");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_NOT_CONTAINS(f.s, "Replace file");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "asked again");
    ASSERT_EQ_INT(send(&fc, "\x1b"), TUI_FC_ACTIVE, "Esc on the question is No, not a cancel");
    send(&fc, "\r");
    ASSERT_EQ_INT(send(&fc, "y"), TUI_FC_OK, "Yes replaces");
    snprintf(want, sizeof want, "%s/a.txt", g_root);
    ASSERT_EQ_STR(fc.path, want, "the existing file");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open again");
    send(&fc, "nodir/x.txt");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "a directory that cannot be read is refused");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "cannot read: No such file or directory"), "with the reason");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

/* Save mode (TUI-144): the file name of the field survives the cursor and the directory changes. */
static void test_save_keeps_name(void) {
    tui_filechooser fc;
    char want[400];
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "report.txt");
    send(&fc, "\x1b[B\x1b[B\x1b[B");                 /* Down over '..', alpha/, beta/ */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "Save as: ") && has(row(&f, 3), "report.txt"), "the labelled field, name kept");
    ASSERT(has(row(&f, 4), "\xe2\x94\x80\xe2\x94\x80"), "a rule under the field");
    ASSERT(has(row(&f, 4), "entries"), "the status is set in the rule");
    send(&fc, "\x1b[B\x1b[B\x1b[B\x1b[B");           /* onto the files, too */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "report.txt") && !has(row(&f, 3), "a.txt"), "a file row does not overwrite it");
    send(&fc, "\x1b[H");                               /* Home: '..' */
    send(&fc, "\x1b[B");                               /* alpha/ */
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "Enter on a directory enters it");
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "alpha is shown");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "alpha/report.txt"), "the name came along");
    send(&fc, "\x1b[A");                               /* '..' */
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "'..' goes up");
    snprintf(want, sizeof want, "%s/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "back");
    fx_draw(&f, &fc);
    ASSERT(has_end(row(&f, 3), "report.txt"), "still there");
    send(&fc, "\x7f");
    send(&fc, "2");                                    /* edit: report.tx2 */
    send(&fc, "\x1b[H\x1b[B");
    send(&fc, "\r");                                   /* alpha/ again */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "alpha/report.tx2"), "an edited name is kept as typed");
    snprintf(want, sizeof want, "%s/alpha/report.tx2", g_root);
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "chosen as typed");
    ASSERT_EQ_STR(fc.path, want, "path");
    tui_filechooser_free(&fc);

    /* Enter on a file row asks before it replaces that file. */
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open again");
    send(&fc, "x.txt\x1b[F");                          /* End: the last row */
    send(&fc, "\x1b[H\x1b[B\x1b[B\x1b[B\x1b[B");
    fx_draw(&f, &fc);
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "an existing file asks");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "Replace file");
    send(&fc, "n");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open mode");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "Open: "), "open mode: its own label");
    tui_filechooser_free(&fc);
    fx_close(&f);
}

static void test_cancel(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    ASSERT_EQ_INT(send(&fc, "\x1b"), TUI_FC_CANCELLED, "Esc cancels");
    ASSERT(fc.path == NULL, "no path");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_CANCELLED, "stays cancelled");
    tui_filechooser_free(&fc);
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    ASSERT_EQ_INT(send(&fc, "\x03"), TUI_FC_CANCELLED, "Ctrl-C cancels");
    tui_filechooser_free(&fc);
}

/* ── Completion, hidden names, filter ────────────────────────────────── */

static void test_tab_completion(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    char want[320];
    send(&fc, "a\t");
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/a ", g_root);
    ASSERT(has(row(&f, 3), "/a") && !has(row(&f, 3), "a.txt") && !has(row(&f, 3), "alpha"),
           "'a' is ambiguous (alpha, a.txt): nothing is added");
    send(&fc, "l\t");
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT(has_end(row(&f, 3), want), "one directory: completed, with a slash");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "and shown");
    send(&fc, "\x1b[B\x1b[A\x15");
    send(&fc, "..\x7f\x7f\x7f");
    send(&fc, "\x15");
    snprintf(want, sizeof want, "%s/", g_root);
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open again");
    send(&fc, "b.\t");
    fx_draw(&f, &fc);
    snprintf(want, sizeof want, "%s/b.eml", g_root);
    ASSERT(has_end(row(&f, 3), want), "one file: completed whole");
    send(&fc, "\x15x\t");                      /* no match: unchanged */
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open again");
    send(&fc, "\x15/nonexistent-dir/q\t");     /* the listing is not of this directory */
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "no completion for a directory not shown");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open once more");
    send(&fc, "\xc3\xa9\t");                   /* a multibyte letter that matches nothing */
    tui_filechooser_free(&fc);
    fx_close(&f);
}

static void test_hidden_toggle_and_filter(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "\x1b[B\x1b[B");                 /* beta */
    send(&fc, "\x1b" "h");                     /* Alt-H */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "7 entries, hidden shown"), "the status says so");
    ASSERT(has(row(&f, 6), ".dots/"), "the hidden directory is in the list");
    ASSERT(has(row(&f, 7), "alpha/") && has(row(&f, 8), "beta/"), "in order");
    ASSERT_EQ_INT(marked_row(&f, 24), 8, "the selection stays on beta");
    send(&fc, "\x1b" "h");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "6 entries") && !has(row(&f, 4), "hidden"), "toggled off");
    tui_filechooser_set_hidden(&fc, 1);
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "hidden shown"), "set_hidden(1)");
    tui_filechooser_set_hidden(&fc, 0);
    tui_filechooser_free(&fc);
    tui_filechooser_set_hidden(&fc, 1);        /* after free: nothing */
    tui_filechooser_set_hidden(NULL, 1);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, "*.eml"), 0, "open with a filter");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "4 entries, filter *.eml"), "the status names the filter");
    ASSERT(has(row(&f, 5), "../") && has(row(&f, 9), "b.eml"), "directories and the match");
    ASSERT(!has(row(&f, 10), "a.txt") && !has(row(&f, 9), "a.txt"), "other files are not listed");
    tui_filechooser_free(&fc);
    fx_close(&f);
}

/* ── A read on its thread ────────────────────────────────────────────── */

/* The reader is held until the test lets it go: the keys work meanwhile,
 * and only the read of the directory shown last is taken in. */
static void test_held_read_does_not_stop_the_keys(void) {
    fake_reset();
    hold(1);
    tui_filechooser fc;
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), 0, "open returns at once");
    ASSERT_EQ_INT(tui_filechooser_loading(&fc), 1, "still reading");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "Reading..."), "the status says so");
    ASSERT(!has(row(&f, 6), "alpha"), "no entries yet");
    send(&fc, "a.txt");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "a.txt"), "the typing field works meanwhile");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "Enter waits for the list");
    ASSERT_EQ_INT(tui_filechooser_poll(&fc), 0, "nothing arrived yet");
    hold(0);
    ASSERT_EQ_INT(settle(&fc), 1, "the read ends");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "6 entries"), "the list is there");
    ASSERT_EQ_INT(marked_row(&f, 24), 9, "the typed name is selected in it");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "and now Enter chooses it");
    tui_filechooser_free(&fc);

    /* Moving on from a read that has not ended, and closing with one held. */
    hold(1);
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), 0, "open");
    send(&fc, "alpha/");
    hold(0);
    ASSERT_EQ_INT(settle(&fc), 1, "the second read is the one taken in");
    ASSERT(has(tui_filechooser_dir(&fc), "alpha/"), "alpha");
    tui_filechooser_free(&fc);
    hold(1);
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), 0, "open");
    tui_filechooser_free(&fc);                 /* the thread ends on its own */
    hold(0);
    ASSERT(threads_ended(), "the freed dialog's reader has ended");
    fx_close(&f);
}

/* tui_filechooser_open() reads the disk on a thread: the listing is taken
 * in when it arrives, and a dialog freed meanwhile leaves its reader. */
static void test_real_reader_thread(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(tui_filechooser_open(&fc, NULL, TUI_FC_OPEN, g_root, NULL), 0, "open");
    ASSERT_EQ_INT(settle(&fc), 1, "the reader's listing is taken in");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 6), "alpha/"), "the tree is listed");
    fx_close(&f);
    tui_filechooser_free(&fc);
    ASSERT_EQ_INT(tui_filechooser_open(&fc, NULL, TUI_FC_OPEN, g_root, NULL), 0, "open");
    tui_filechooser_free(&fc);
    ASSERT(threads_ended(), "the freed dialog's reader has ended");
}

/* ── The real source ─────────────────────────────────────────────────── */

static const tui__fc_entry *entry_named(const tui__fc_entry *ent, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (strcmp(ent[i].name, name) == 0) return &ent[i];
    return NULL;
}

static void free_entries(tui__fc_entry *ent, int n) {
    for (int i = 0; i < n; i++) free(ent[i].name);
    free(ent);
}

static void test_disk_listing(void) {
    const tui__fc_source *d = &tui__fc_disk;
    tui__fc_entry *ent;
    int n;
    ASSERT_EQ_INT(d->list(d->ctx, g_root, &ent, &n), 0, "the tree is listed");
    ASSERT(entry_named(ent, n, ".") == NULL && entry_named(ent, n, "..") == NULL, "no . and ..");
    ASSERT(entry_named(ent, n, ".dots") != NULL, "hidden names too: the chooser hides them");
    const tui__fc_entry *e = entry_named(ent, n, "zlink");
    ASSERT(e && e->is_dir == 1, "a link to a directory is a directory");
    e = entry_named(ent, n, "C.TXT");
    ASSERT(e && e->is_dir == 0 && e->size == 5 * 1024 * 1024 && e->mtime == 1767323045, "a file's facts");
    free_entries(ent, n);
    ASSERT_EQ_INT(d->list(d->ctx, "/nonexistent-dir-xyz/", &ent, &n), ENOENT, "a missing directory");
    ASSERT(ent == NULL && n == 0, "nothing to free");
    fault_arm(F_REALLOC, 0, 1, ENOMEM);
    ASSERT_EQ_INT(d->list(d->ctx, g_root, &ent, &n), ENOMEM, "the list cannot grow");
    fault_reset();
    fault_arm(F_MALLOC, 1, 1, ENOMEM);
    ASSERT_EQ_INT(d->list(d->ctx, g_root, &ent, &n), ENOMEM, "a name cannot be copied");
    fault_reset();
    ASSERT(ent == NULL && n == 0, "what was read is freed");
    fault_arm(F_READDIR, 3, 1, EIO);
    ASSERT_EQ_INT(d->list(d->ctx, g_root, &ent, &n), EIO, "a read error is not the end of the list");
    ASSERT_EQ_INT(fault_calls(F_READDIR), 4, "it came after three entries");
    fault_reset();
    ASSERT(ent == NULL && n == 0, "what was read before it is freed");
}

/* A directory with read but no search right: the names, but no facts. */
static void make_locked(char *dir, size_t cap) {
    snprintf(dir, cap, "%s/fc-locked-%d", TUIKIT_TEST_TMPDIR, (int)getpid());
    char p[400];
    ASSERT(mkdir(dir, 0755) == 0, "the directory");
    snprintf(p, sizeof p, "%s/sub", dir);
    ASSERT(mkdir(p, 0755) == 0, "a directory in it");
    snprintf(p, sizeof p, "%s/file.txt", dir);
    FILE *fp = fopen(p, "w");
    ASSERT(fp != NULL, "a file in it");
    if (fp) ASSERT_EQ_INT(fclose(fp), 0, "the file is written");
    ASSERT_EQ_INT(chmod(dir, 0644), 0, "the search right is taken");
    struct stat st;
    errno = 0;
    ASSERT(stat(p, &st) == -1 && errno == EACCES, "its entries cannot be read (the test runs as an ordinary user)");
}

static void drop_locked(const char *dir) {
    char p[400];
    ASSERT_EQ_INT(chmod(dir, 0755), 0, "the search right is given back");
    snprintf(p, sizeof p, "%s/file.txt", dir);
    ASSERT_EQ_INT(unlink(p), 0, "the file is removed");
    snprintf(p, sizeof p, "%s/sub", dir);
    ASSERT_EQ_INT(rmdir(p), 0, "the inner directory is removed");
    ASSERT_EQ_INT(rmdir(dir), 0, "the directory is removed");
}

static void test_disk_unknown_entries(void) {
    char dir[300];
    make_locked(dir, sizeof dir);
    const tui__fc_source *d = &tui__fc_disk;
    tui__fc_entry *ent;
    int n;
    ASSERT_EQ_INT(d->list(d->ctx, dir, &ent, &n), 0, "the names are listed");
    ASSERT_EQ_INT(n, 2, "both");
    const tui__fc_entry *e = entry_named(ent, n, "file.txt");
    ASSERT(e && e->unknown == 1 && e->is_dir == 0, "a file whose facts cannot be read is unknown");
    e = entry_named(ent, n, "sub");
    ASSERT(e && e->unknown == 1 && e->is_dir == 1, "a directory keeps the type of the listing");
    free_entries(ent, n);
    ASSERT_EQ_INT(d->list(d->ctx, g_root, &ent, &n), 0, "the tree");
    e = entry_named(ent, n, "a.txt");
    ASSERT(e && e->unknown == 0, "an entry that can be read is known");
    free_entries(ent, n);

    /* The chooser: "?" for what is not known, and DIR mode still has the directory. */
    tui_filechooser fc;
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, dir), 0), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "2 entries"), "both are counted");
    ASSERT(has(row(&f, 6), "sub/") && has(row(&f, 6), "  ? ") && !has(row(&f, 6), "1970"),
           "the directory: no date");
    ASSERT(has(row(&f, 7), "file.txt") && has(row(&f, 7), "     ? ?"), "the file: no size, no date");
    ASSERT(!has(row(&f, 7), "1970") && !has(row(&f, 7), "0B"), "not an empty file of 1970");
    tui_filechooser_free(&fc);
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_DIR, dir), 0), 0, "open for a directory");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "1 entry"), "the directory is offered");
    ASSERT(has(row(&f, 7), "sub/"), "after . and ..");
    tui_filechooser_free(&fc);
    fx_close(&f);
    drop_locked(dir);
}

static void test_disk_home_cwd_and_time(void) {
    const tui__fc_source *d = &tui__fc_disk;
    char got[1024], want[1024];
    ASSERT_EQ_INT(d->cwd(d->ctx, got, sizeof got), 0, "the working directory");
    ASSERT_EQ_STR(got, getcwd(want, sizeof want), "as getcwd says");
    ASSERT_EQ_INT(d->cwd(d->ctx, got, 2), -1, "too long for the buffer");
    struct passwd pw, *res = NULL;
    char pwbuf[1024];
    ASSERT_EQ_INT(getpwuid_r(getuid(), &pw, pwbuf, sizeof pwbuf, &res), 0, "passwd entry");
    char *home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
    ASSERT_EQ_INT(setenv("HOME", "/the/home", 1), 0, "HOME");
    ASSERT(d->home(d->ctx, "", got, sizeof got) == 0 && strcmp(got, "/the/home") == 0, "$HOME wins");
    ASSERT_EQ_INT(setenv("HOME", "relative", 1), 0, "a relative HOME");
    ASSERT(d->home(d->ctx, "", got, sizeof got) == 0 && strcmp(got, res->pw_dir) == 0, "the passwd home");
    ASSERT_EQ_INT(home ? setenv("HOME", home, 1) : unsetenv("HOME"), 0, "HOME as it was");
    free(home);
    ASSERT_EQ_INT(getpwnam_r("root", &pw, pwbuf, sizeof pwbuf, &res), 0, "root's entry");
    ASSERT(res && d->home(d->ctx, "root", got, sizeof got) == 0 && strcmp(got, res->pw_dir) == 0, "~root");
    ASSERT_EQ_INT(d->home(d->ctx, "no-such-user-xyz", got, sizeof got), -1, "no such user");
    ASSERT_EQ_INT(d->home(d->ctx, "root", got, 2), -1, "too long for the buffer");
    fault_arm(F_MALLOC, 0, 1, ENOMEM);
    ASSERT_EQ_INT(d->home(d->ctx, "root", got, sizeof got), -1, "no memory for the passwd entry");
    fault_reset();
    struct tm a, b;
    time_t t = 1767323045;
    ASSERT_EQ_INT(d->local_time(d->ctx, t, &a), 0, "a time that can be told");
    localtime_r(&t, &b);
    ASSERT(a.tm_year == b.tm_year && a.tm_mday == b.tm_mday && a.tm_hour == b.tm_hour &&
           a.tm_min == b.tm_min, "the local time");
    time_t far = (time_t)LLONG_MAX;
    ASSERT_EQ_INT(d->local_time(d->ctx, far, &a), -1, "a year past int: no time, not 1970");
}

/* ── Failures ────────────────────────────────────────────────────────── */

static void test_unreadable_and_arguments(void) {
    tui_filechooser fc;
    tui__fc_open_args a = args(TUI_FC_OPEN, "/nonexistent-dir-xyz");
    a.title = "Missing";
    ASSERT_EQ_INT(open_fake(&fc, a, 0), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 2), "Missing"), "the given title");
    ASSERT(has(row(&f, 4), "cannot read: No such file or directory"), "the reason is shown");
    send(&fc, "x\r");
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "still open");
    fx_close(&f);
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(tui_filechooser_open(NULL, NULL, TUI_FC_OPEN, NULL, NULL), -1, "NULL");
    ASSERT_EQ_INT(errno, EINVAL, "EINVAL");
    ASSERT_EQ_INT(tui_filechooser_open(&fc, NULL, (tui_fc_mode)7, NULL, NULL), -1, "bad mode");
    ASSERT_EQ_INT(tui_filechooser_poll(NULL), 0, "poll(NULL)");
    ASSERT_EQ_INT(tui_filechooser_loading(NULL), 0, "loading(NULL)");
    ASSERT(tui_filechooser_dir(NULL) == NULL, "dir(NULL)");
    ASSERT_EQ_INT(tui_filechooser_handle(NULL, NULL), TUI_FC_CANCELLED, "handle(NULL)");

    /* The start directory and the filter are optional. */
    g_fake.cwd = "/the-working-dir";
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, NULL), 0), 0, "start NULL: the working directory");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/the-working-dir/", "it is the working directory");
    tui_event none = { .type = TUI_EV_NONE };
    ASSERT_EQ_INT(tui_filechooser_handle(&fc, &none), TUI_FC_ACTIVE, "other events");
    ASSERT_EQ_INT(tui_filechooser_handle(&fc, NULL), TUI_FC_ACTIVE, "no event");
    tui_filechooser_free(&fc);
    ASSERT_EQ_INT(tui_filechooser_handle(&fc, &none), TUI_FC_ACTIVE, "after free: nothing");
    g_fake.cwd = NULL;
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, "rel"), 0), 0, "no working directory");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/rel/", "a relative start is taken from the root");
    tui_filechooser_free(&fc);
    fake_reset();
}

/* A link to nothing is listed as itself; a typed path that is too long is refused. */
static void test_dangling_link_and_long_typing(void) {
    char dir[300], link[400];
    snprintf(dir, sizeof dir, "%s/fc-dangling-%d", TUIKIT_TEST_TMPDIR, (int)getpid());
    snprintf(link, sizeof link, "%s/nowhere", dir);
    ASSERT(mkdir(dir, 0755) == 0, "the directory");
    ASSERT(symlink("/nonexistent-target-xyz", link) == 0, "the dangling link");
    tui_filechooser fc;
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, dir), 0), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    int shown = 0;
    for (int r = 4; r < 24; r++) shown += has(row(&f, r), "nowhere");
    ASSERT_EQ_INT(shown, 1, "the link is in the list");
    tui_filechooser_free(&fc);
    ASSERT_EQ_INT(unlink(link), 0, "the link is removed");
    ASSERT_EQ_INT(rmdir(dir), 0, "the directory is removed");

    /* A start directory of 3000 characters (it does not exist: the list says so), and a relative path of 3000 typed. */
    char start[3100];
    start[0] = '/';
    memset(start + 1, 'a', 3000);
    start[3001] = '\0';
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, start), 0), 0, "open at a long directory");
    send(&fc, "\x15");                                   /* Ctrl-U clears the field */
    char typed[101];
    memset(typed, 'b', 100);
    typed[100] = '\0';
    for (int i = 0; i < 30; i++) send(&fc, typed);       /* the decoder takes a short run at a time */
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_ACTIVE, "still open");
    fx_draw(&f, &fc);
    int refused = 0;
    for (int r = 0; r < 24; r++) refused += has(row(&f, r), "path too long");
    ASSERT(refused >= 1, "the path is refused as too long");
    tui_filechooser_free(&fc);
    fx_close(&f);
}

/* An open that fails, and one that opens without a read: with the reason. */
static void open_fails(fault_fn fn, int skip, int err, const char *what) {
    tui_filechooser fc;
    fault_arm(fn, skip, 1, err);
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), -1, what);
    ASSERT_EQ_INT(errno, err, what);
    fault_reset();
}

typedef struct {
    fault_fn    fn;
    int         skip, err;
    const char *reason;     /* the status row */
} Fault;

static void opens_without_read(Fx *f, Fault ft) {
    tui_filechooser fc;
    fault_arm(ft.fn, ft.skip, 1, ft.err);
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), 0, ft.reason);
    ASSERT_EQ_INT(tui_filechooser_loading(&fc), 0, "no read was started");
    fx_draw(f, &fc);
    ASSERT(has(row(f, 4), ft.reason), ft.reason);
    tui_filechooser_free(&fc);
    fault_reset();
}

static void test_open_faults(void) {
    fake_reset();
    open_fails(F_CALLOC, 0, ENOMEM, "calloc fails");
    open_fails(F_SOCKETPAIR, 0, EMFILE, "socketpair fails");
    open_fails(F_MALLOC, 0, ENOMEM, "the title cannot be copied");
    tui_filechooser fc;
    char longpath[5000];
    memset(longpath, 'x', sizeof longpath - 1);
    longpath[0] = '/';
    longpath[sizeof longpath - 1] = '\0';
    errno = EDOM;                              /* a stale errno is not the answer */
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, longpath), 0), -1, "a path too long");
    ASSERT_EQ_INT(errno, ENAMETOOLONG, "a path too long: ENAMETOOLONG");
    errno = 0;
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, longpath + 1), 0), -1, "a relative path too long");
    ASSERT_EQ_INT(errno, ENAMETOOLONG, "a relative path too long: ENAMETOOLONG");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    opens_without_read(&f, (Fault){ F_CALLOC, 1, ENOMEM, "cannot read: Cannot allocate memory" });   /* the job */
    opens_without_read(&f, (Fault){ F_PTHREAD_CREATE, 0, EAGAIN, "cannot read: Resource temporarily unavailable" });
    opens_without_read(&f, (Fault){ F_FCNTL, 0, EMFILE, "cannot read: Too many open files" });   /* its descriptor */
    fx_close(&f);
    ASSERT(threads_ended(), "no reader is left");
}

/* Failures after the open are shown, never read as data: a directory that
 * cannot be read to its end, a time that cannot be told, rows without
 * memory, a replace question that cannot be asked. */
static void test_failures_shown(void) {
    fake_reset();
    tui_filechooser fc;
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fault_arm(F_READDIR, 2, 1, EIO);
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    fault_reset();
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "cannot read: Input/output error"), "a read error is shown");
    ASSERT(!has(row(&f, 4), "entries"), "not a short list");
    tui_filechooser_free(&fc);

    g_fake.time_fails = 1;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 9), "a.txt") && has(row(&f, 9), "    3B ?"), "the size, and no date");
    ASSERT(!has(row(&f, 9), "1970"), "not 1970");
    g_fake.time_fails = 0;
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 9), "    3B 2026-01-02 03:04"), "the date when it can be told");

    fault_arm(F_MALLOC, 0, 1, ENOMEM);
    tui_filechooser_set_hidden(&fc, 1);        /* the rows are made again */
    fault_reset();
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "cannot read: Cannot allocate memory"), "no memory for the rows is shown");
    ASSERT(!has(row(&f, 4), "0 entries"), "not an empty directory");
    tui_filechooser_set_hidden(&fc, 0);
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "6 entries"), "the rows are back");
    tui_filechooser_free(&fc);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_SAVE, NULL, NULL), 0, "open to save");
    send(&fc, "a.txt");
    tui_event enter = { .type = TUI_EV_KEY, .key = TUI_KEY_ENTER };
    fault_arm(F_MALLOC, 0, 1, ENOMEM);
    ASSERT_EQ_INT(tui_filechooser_handle(&fc, &enter), TUI_FC_ACTIVE, "the question cannot be made");
    fault_reset();
    fx_draw(&f, &fc);
    ASSERT_SCREEN_NOT_CONTAINS(f.s, "Replace file");
    ASSERT(has(row(&f, 4), "cannot ask to replace: Cannot allocate memory"), "the refusal is shown");
    ASSERT_EQ_INT(tui_filechooser_handle(&fc, &enter), TUI_FC_ACTIVE, "asked again");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "Replace file");
    tui_filechooser_free(&fc);
    fx_close(&f);
}

/* Every allocation of an open in turn: it either fails or opens without a
 * read.  The reader finds an error at once and allocates nothing. */
static void test_every_allocation_of_an_open(void) {
    fake_reset();
    g_fake.list_err = EACCES;
    tui_filechooser fc;
    fault_reset();
    ASSERT_EQ_INT(open_fake(&fc, args(TUI_FC_OPEN, g_root), 1), 0, "a clean open");
    int mallocs = fault_calls(F_MALLOC);
    tui_filechooser_free(&fc);
    ASSERT(threads_ended(), "the clean open's reader has ended");
    int no_read = 0, refused = 0;
    for (int skip = 0; skip < mallocs; skip++) {
        fault_reset();
        fault_arm(F_MALLOC, skip, 1, ENOMEM);
        if (open_fake(&fc, args(TUI_FC_OPEN, g_root), 1) != 0) {
            refused++;
        } else {
            no_read += !tui_filechooser_loading(&fc);
            tui_filechooser_free(&fc);
        }
        ASSERT(threads_ended(), "this open's reader has ended");
    }
    fault_reset();
    ASSERT(refused >= 1, "an allocation of the open itself can fail");
    ASSERT(no_read >= 1, "and so can the one of the read: the dialog opens, without a list");
    fake_reset();
}

/* ── Small terminals and long lists ──────────────────────────────────── */

static void test_small_and_scrolling(void) {
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 9, 30) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "Open file");
    ASSERT_SCREEN_CONTAINS(f.s, "alpha/");
    ASSERT(!has(row(&f, 4), "2026"), "a narrow list drops the size and the date");
    send(&fc, "\x1b[F");                       /* End: scrolls */
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "C.TXT");
    fx_close(&f);
    ASSERT(fx_open(&f, 4, 12) == 0, "a tiny screen");
    fx_draw(&f, &fc);                          /* must not crash */
    fx_close(&f);
    tui_filechooser_free(&fc);
}

static void test_many_entries(void) {
    char sub[300];
    snprintf(sub, sizeof sub, "%s/many", g_root);
    mkdir(sub, 0755);
    for (int i = 0; i < 150; i++) {
        char name[32];
        snprintf(name, sizeof name, "many/f%03d", i);
        fc_tree_file(g_root, name, 1);
    }
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "many", NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 4), "150 entries"), "count");
    send(&fc, "\x1b[6~");
    fx_draw(&f, &fc);
    int sel = marked_row(&f, 24);
    ASSERT(sel > 5, "PgDn moves the selection a page down");
    send(&fc, "\x1b[6~");
    fx_draw(&f, &fc);
    ASSERT(marked_row(&f, 24) >= 5, "the marked row stays on the screen");
    send(&fc, "\x1b[5~");
    fx_draw(&f, &fc);
    ASSERT(marked_row(&f, 24) >= 5, "PgUp keeps it on the screen as well");
    send(&fc, "\x1b[F");
    fx_draw(&f, &fc);
    ASSERT_SCREEN_CONTAINS(f.s, "f149");
    ASSERT_EQ_INT(pty_cell_text(f.s, 8, 78)[0] != 0, 1, "a scroll bar in the padding column");
    fx_close(&f);
    tui_filechooser_free(&fc);
}

/* The cursor of the field, in display cells (screen row 3, content starts at column 3 of a 40-column screen). */
static void test_field_cursor_cells(void) {
    const int L = 3 + 6;                    /* the content column, and the label "Open: " */
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 40) == 0, "fixtures");
    send(&fc, "\x15");
    send(&fc, "\xc3\xa9\xc3\xa1\xc5\x91");              /* three accented letters: one cell each */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, L + 3);
    send(&fc, "\xe6\x97\xa5\xe6\x9c\xac");              /* two wide characters: two cells each */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, L + 3 + 4);
    ASSERT(has(row(&f, 3), "éáő日本"), "the text is drawn");
    send(&fc, "\x1b[D");                                 /* Left over a wide character */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, L + 3 + 2);
    send(&fc, "\x1b[D\x1b[D");                           /* Left over the accented ones */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, L + 2);

    /* A path longer than the field: it scrolls and the cursor follows, at the right edge. */
    send(&fc, "\x15");
    for (int i = 0; i < 30; i++) send(&fc, "\xc3\xa9\xc3\xa9");     /* 60 cells, field is 28 */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, 3 + 33);
    ASSERT(has(row(&f, 3), "éééé"), "the end of the text is shown");
    send(&fc, "\x01");                                   /* Ctrl-A: back to the start (Home moves the list) */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, L);
    send(&fc, "\x15");
    for (int i = 0; i < 40; i++) send(&fc, "\xe6\x97\xa5");        /* 80 cells of wide characters */
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, 3 + 33);
    ASSERT(has(row(&f, 3), "日日日"), "the wide characters are drawn whole at the edge");
    send(&fc, "\x1b[D\x1b[D\x1b[D");
    fx_draw(&f, &fc);
    ASSERT_CURSOR(f.s, 3, 3 + 27);          /* 3 wide characters left: 6 cells */
    tui_filechooser_free(&fc);
    fx_close(&f);
}

/* "~", "~/..." and "~user/..." are looked up as the home directory; the field keeps what was typed. */
static void test_tilde(void) {
    fake_reset();
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "alpha", NULL), 0, "open in alpha");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    char want[400];
    send(&fc, "\x15~/");                                 /* typing the slash shows the home */
    snprintf(want, sizeof want, "%s/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "~/ shows the home directory");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "~/") && !has(row(&f, 3), "fc-unit"), "the field keeps the tilde");
    send(&fc, "al\t");                                  /* completes against the home's entries */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "~/alpha/"), "Tab completes after ~/");
    send(&fc, "\x15~\t");                               /* a bare ~ completes to ~/ */
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "~/"), "Tab on ~");
    send(&fc, "\x15~\r");                               /* Enter on a bare ~ opens the home */
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "Enter on ~ opens the home directory");
    send(&fc, "\x15~/alpha\r");                         /* Enter on a directory keeps the typed form */
    snprintf(want, sizeof want, "%s/alpha/", g_root);
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), want, "~/alpha opens");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "~/alpha/"), "the field shows ~/alpha/");
    snprintf(want, sizeof want, "%s/alpha/inner.txt", g_root);
    ASSERT_EQ_INT(send(&fc, "inner.txt\r"), TUI_FC_OK, "a file under ~ is chosen");
    ASSERT_EQ_STR(fc.path, want, "as an absolute path");
    tui_filechooser_free(&fc);
    fx_close(&f);

    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "alpha", NULL), 0, "open again");
    send(&fc, "\x15~root/");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/root-of-the-fake/", "~user/ is that user's home");
    send(&fc, "\x15~no-such-user-xyz/");                 /* no home: a relative name below the shown directory */
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/root-of-the-fake/~no-such-user-xyz/", "no home: taken as typed");
    send(&fc, "\x15~no-such-user-xyz\t\r");
    ASSERT_EQ_INT(fc.state, TUI_FC_ACTIVE, "no home: nothing chosen");
    tui_filechooser_free(&fc);
    g_fake.home = "/";
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "alpha", NULL), 0, "a home of /");
    send(&fc, "\x15~/");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/", "~/ is /");
    tui_filechooser_free(&fc);
    g_fake.home = "/home///";
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, "alpha", NULL), 0, "a home with trailing slashes");
    send(&fc, "\x15~/x");
    ASSERT_EQ_STR(tui_filechooser_dir(&fc), "/home/", "they are dropped");
    tui_filechooser_free(&fc);
    fake_reset();
}

/* A path with a space: typed, completed and chosen. */
static void test_name_with_a_space(void) {
    char sp[400], want[400];
    snprintf(sp, sizeof sp, "%s/with space", g_root);
    ASSERT(mkdir(sp, 0755) == 0 || errno == EEXIST, "a directory with a space");
    snprintf(want, sizeof want, "%s/with space/in side.txt", g_root);
    FILE *fp = fopen(want, "w");
    ASSERT(fp != NULL, "a file with a space");
    if (fp) fclose(fp);
    tui_filechooser fc;
    ASSERT_EQ_INT(open_at(&fc, TUI_FC_OPEN, NULL, NULL), 0, "open");
    Fx f;
    ASSERT(fx_open(&f, 24, 80) == 0, "fixtures");
    send(&fc, "wi\t");
    send(&fc, "in\t");
    fx_draw(&f, &fc);
    ASSERT(has(row(&f, 3), "with space/in side.txt"), "Tab completes names with spaces");
    ASSERT_EQ_INT(send(&fc, "\r"), TUI_FC_OK, "chosen");
    ASSERT_EQ_STR(fc.path, want, "the path with a space");
    tui_filechooser_free(&fc);
    fx_close(&f);
}

static const TestCase tests[] = {
    TEST_CASE(test_list_order_and_columns),
    TEST_CASE(test_selection_colours),
    TEST_CASE(test_field_follows_rows),
    TEST_CASE(test_typing_selects_and_changes_directory),
    TEST_CASE(test_enter_directory_and_backspace_up),
    TEST_CASE(test_dotdot_typed),
    TEST_CASE(test_open_mode),
    TEST_CASE(test_dir_mode),
    TEST_CASE(test_save_mode),
    TEST_CASE(test_save_keeps_name),
    TEST_CASE(test_cancel),
    TEST_CASE(test_tab_completion),
    TEST_CASE(test_hidden_toggle_and_filter),
    TEST_CASE(test_held_read_does_not_stop_the_keys),
    TEST_CASE(test_real_reader_thread),
    TEST_CASE(test_disk_listing),
    TEST_CASE(test_disk_unknown_entries),
    TEST_CASE(test_disk_home_cwd_and_time),
    TEST_CASE(test_unreadable_and_arguments),
    TEST_CASE(test_dangling_link_and_long_typing),
    TEST_CASE(test_open_faults),
    TEST_CASE(test_failures_shown),
    TEST_CASE(test_every_allocation_of_an_open),
    TEST_CASE(test_small_and_scrolling),
    TEST_CASE(test_many_entries),
    TEST_CASE(test_field_cursor_cells),
    TEST_CASE(test_tilde),
    TEST_CASE(test_name_with_a_space),
};

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    make_tree();
    fake_reset();
    int rc = RUN_SUITE("filechooser", tests, 150, 120);
    drop_tree();
    return rc;
}
