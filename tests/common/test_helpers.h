/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* The project's own test runner and assertions. */

#ifndef TUIKIT_TEST_HELPERS_H
#define TUIKIT_TEST_HELPERS_H

/*
 * The project's own test runner: no external test framework.  The
 * assertion counters and the screen assertions are libptytest's
 * (pty_assert.h); libptytest is a dependency of the tests only.
 *
 * One executable per suite, so a crash in one suite cannot take another's
 * results with it.  Each suite:
 *   - runs every test under one generous hang limit, which names the wait it
 *     ends (policies/test-strategies-model.md, pattern 3);
 *   - takes an optional filter argument to run only the tests whose name
 *     contains it, and "-l" to list them;
 *   - reports its assertion count and fails if a full run made fewer
 *     assertions than its floor, so a deleted registration line or an
 *     early return cannot pass unnoticed.
 *
 * Every equality assertion prints the observed value next to the expected
 * one.  See policies/testing-model.md.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "pty_assert.h"
#include "wait.h"

#include "faults.h"
#include "tuikit/scheme.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern int g_tests_run;
extern int g_tests_failed;

typedef struct {
    const char *name;
    void (*fn)(void);
} TestCase;

#define TEST_CASE(fn) { #fn, fn }

/* "No limit" for a wait of libptytest, whose calls take a time: the hang
 * limit ends a test long before it, so it never decides. */
#define TEST_NO_LIMIT (60 * 60 * 1000)

/* The one hang limit of a test, in seconds. */
#define TEST_HANG_S 300

__attribute__((unused)) static const char *g_test_name = "";
__attribute__((unused)) static PtySession *g_wait_session;

/* The process ends here, so stdio in a signal handler costs nothing that is
 * still needed. */
static inline void test_hang(int sig) {
    (void)sig;
    printf("\n  [HANG] %s: the hang limit passed", g_test_name);
    if (g_wait_what)
        printf(" while waiting at %s:%d for %s\n", g_wait_file, g_wait_line, g_wait_what);
    else
        printf(" outside a named wait\n");
    if (g_wait_session) pty_screen_dump(g_wait_session, stdout);
    fflush(stdout);
    _exit(EXIT_FAILURE);
}

/* Every wait of libptytest names itself, also inside the ASSERT_ macros. */
#define TEST_PTY_WAIT_(s, what, call) \
    (g_wait_session = (s), TEST_WAIT_(what, call))
#define pty_wait_for(s, text, ms) \
    TEST_PTY_WAIT_(s, "the text " #text, (pty_wait_for)(s, text, ms))
#define pty_wait_until(s, pred, ctx, ms) \
    TEST_PTY_WAIT_(s, "the predicate " #pred, (pty_wait_until)(s, pred, ctx, ms))
#define pty_wait_exit(s, ms) \
    TEST_PTY_WAIT_(s, "the exit of the child", (pty_wait_exit)(s, ms))
#define pty_wait_region(s, reg, expected, ms, report, size) \
    TEST_PTY_WAIT_(s, "the region " #expected, \
                   (pty_wait_region)(s, reg, expected, ms, report, size))
#define pty_wait_region_style(s, reg, expected, legend, ms, report, size) \
    TEST_PTY_WAIT_(s, "the style " #expected, \
                   (pty_wait_region_style)(s, reg, expected, legend, ms, report, size))
#define pty_close(s) \
    (g_wait_session = NULL, test_waiting("pty_close", __FILE__, __LINE__), \
     (pty_close)(s), (void)test_waited(0))

/* Writes @p n bytes of @p p into @p out as a C-like literal, escaping
 * everything that is not printable ASCII. */
static inline void test_escape(const char *p, size_t n, char *out, size_t outsz) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 5 < outsz; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c == 0x1B)       o += (size_t)snprintf(out + o, outsz - o, "\\e");
        else if (c == '\\')  o += (size_t)snprintf(out + o, outsz - o, "\\\\");
        else if (c == '"')   o += (size_t)snprintf(out + o, outsz - o, "\\\"");
        else if (c < 0x20 || c >= 0x7F)
                             o += (size_t)snprintf(out + o, outsz - o, "\\x%02X", c);
        else                 out[o++] = (char)c;
    }
    out[o < outsz ? o : outsz - 1] = '\0';
}

#define ASSERT_EQ_INT(actual, expected, what) do { \
    g_tests_run++; \
    long long _a = (long long)(actual), _e = (long long)(expected); \
    if (_a != _e) { \
        PTY_ASSERT_FAIL_("%s: expected %lld, got %lld", what, _e, _a); \
        return; \
    } \
} while (0)

#define ASSERT_EQ_STR(actual, expected, what) do { \
    g_tests_run++; \
    const char *_a = (actual), *_e = (expected); \
    if (!_a || strcmp(_a, _e) != 0) { \
        char _ea[512], _ee[512]; \
        test_escape(_a ? _a : "(null)", _a ? strlen(_a) : 6, _ea, sizeof(_ea)); \
        test_escape(_e, strlen(_e), _ee, sizeof(_ee)); \
        PTY_ASSERT_FAIL_("%s: expected \"%s\", got \"%s\"", what, _ee, _ea); \
        return; \
    } \
} while (0)

/* Exact bytes: @p len bytes at @p data against the literal @p expected. */
#define ASSERT_BYTES(data, len, expected, what) do { \
    g_tests_run++; \
    const char *_d = (const char *)(data); size_t _l = (len); \
    const char *_x = (expected); size_t _xl = strlen(_x); \
    if (_l != _xl || (_l && memcmp(_d, _x, _l) != 0)) { \
        char _ea[2048], _ee[2048]; \
        test_escape(_d ? _d : "", _d ? _l : 0, _ea, sizeof(_ea)); \
        test_escape(_x, _xl, _ee, sizeof(_ee)); \
        PTY_ASSERT_FAIL_("%s:\n    expected \"%s\"\n    got      \"%s\"", what, _ee, _ea); \
        return; \
    } \
} while (0)

/* For ASSERT_WAIT_CURSOR: true when the cursor is at {row, col}. */
static inline int test_cursor_at_(PtySession *s, void *ctx) {
    const int *want = (const int *)ctx;
    int r = -1, c = -1;
    pty_cursor(s, &r, &c);
    return r == want[0] && c == want[1];
}

/* Waits until the cursor is at (row, col): the cursor may be placed by a
 * write of its own, after the text a region wait already saw. */
#define ASSERT_WAIT_CURSOR(s, row, col, what) do { \
    g_tests_run++; \
    int _want[2] = { (row), (col) }; \
    if (pty_wait_until(s, test_cursor_at_, _want, TEST_NO_LIMIT) != 0) { \
        int _r = -1, _c = -1; \
        pty_cursor(s, &_r, &_c); \
        PTY_ASSERT_FAIL_("%s: cursor expected at %d,%d, got %d,%d", what, _want[0], _want[1], _r, _c); \
        return; \
    } \
} while (0)

/* For ASSERT_WAIT_GONE: true when @p ctx (text) is not on the screen. */
static inline int test_text_gone_(PtySession *s, void *ctx) {
    return !pty_screen_contains(s, (const char *)ctx);
}

/* Waits until @p text is no longer on the screen: a dialog has closed.
 * (Waiting for text that is on the screen either way proves nothing.) */
#define ASSERT_WAIT_GONE(s, text) do { \
    g_tests_run++; \
    if (pty_wait_until(s, test_text_gone_, (void *)(text), TEST_NO_LIMIT) != 0) { \
        PTY_ASSERT_FAIL_S_(s, (const char *)NULL, "\"%s\" still on the screen", text); \
        pty_screen_dump(s, PTY_ASSERT_OUT); \
        return; \
    } \
} while (0)

/* 1 when @p name is one of the space-separated words of @p list. */
static inline int test_name_listed(const char *list, const char *name) {
    size_t n = strlen(name);
    for (const char *p = list; (p = strstr(p, name)) != NULL; p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0')) return 1;
    return 0;
}

/* The environment every test starts in (policies/testing-model.md, "Isolate
 * the environment"): the colour scheme and the user's files come from an
 * empty directory under the build tree, not from the machine the test runs
 * on.  The path of /etc/tuikit is closed by the open() wrapper of faults.c.
 * The runner sets it before the first test and again after every test, so a
 * test that changed it leaves nothing behind. */
static inline void test_environment(void) {
    static const char home[] = TUIKIT_TEST_TMPDIR "/home-empty";
    if (mkdir(home, 0700) != 0 && errno != EEXIST) {
        perror("test_environment: mkdir");
        _exit(EXIT_FAILURE);
    }
    setenv("HOME", home, 1);
    setenv("XDG_CONFIG_HOME", home, 1);
    unsetenv("COLORTERM");
    unsetenv("NO_COLOR");
}

/* What a test leaves to be undone (a closed session, a restored value) is
 * registered here and runs, last in first out, after the test, passed or
 * failed. */
#define TEST_DEFER_MAX 64
typedef void (*test_defer_fn)(void *);
static struct { test_defer_fn fn; void *ctx; } g_test_defers[TEST_DEFER_MAX];
static int g_test_defer_count;

__attribute__((unused)) static void test_defer(test_defer_fn fn, void *ctx) {
    if (g_test_defer_count >= TEST_DEFER_MAX) {
        fprintf(stderr, "test_defer: the stack of %d is full\n", TEST_DEFER_MAX);
        _exit(EXIT_FAILURE);
    }
    g_test_defers[g_test_defer_count].fn = fn;
    g_test_defers[g_test_defer_count].ctx = ctx;
    g_test_defer_count++;
}

/* The mock of the time check, in the suites that link it. */
extern void tc_reset(void) __attribute__((weak));

/* The one reset after every test. */
static inline void test_reset(void) {
    while (g_test_defer_count > 0) {
        g_test_defer_count--;
        g_test_defers[g_test_defer_count].fn(g_test_defers[g_test_defer_count].ctx);
    }
    fault_reset();
    if (tc_reset) tc_reset();
    test_environment();
    tui_scheme_init();   /* the active scheme is the one of that environment */
}

static inline int test_run_suite(const char *suite, const TestCase *tests,
                                 size_t count, int min_assertions,
                                 int argc, char **argv) {
    const char *filter = argc > 1 ? argv[1] : NULL;

    if (filter && strcmp(filter, "-l") == 0) {
        for (size_t i = 0; i < count; i++) printf("%s\n", tests[i].name);
        return EXIT_SUCCESS;
    }

    signal(SIGALRM, test_hang);
    setvbuf(stdout, NULL, _IOLBF, 0);

    printf("--- %s ---\n", suite);
    test_environment();
    /* The tests a named run of manage.sh chose (exact names, spaces). */
    const char *only = getenv("TUIKIT_TEST_ONLY");
    if (only && !*only) only = NULL;
    int selected = 0;
    for (size_t i = 0; i < count; i++) {
        if (filter && !strstr(tests[i].name, filter)) continue;
        if (only && !test_name_listed(only, tests[i].name)) continue;
        selected++;
        int failed_before = g_tests_failed;
        printf("  %s...\n", tests[i].name);
        g_test_name = tests[i].name;
        alarm(TEST_HANG_S);
        tests[i].fn();
        alarm(0);
        test_reset();
        printf("  %s %s\n", tests[i].name, g_tests_failed != failed_before ? "FAIL" : "PASS");
    }

    printf("\n--- Results: %s ---\n", suite);
    printf("Tests:            %d\n", selected);
    printf("Assertions run:   %d\n", g_tests_run);
    printf("Assertions failed:%d\n", g_tests_failed);

    if (filter && selected == 0) {
        printf("FAIL: no test matches \"%s\"\n", filter);
        return EXIT_FAILURE;
    }
    if (!filter && !only && g_tests_run < min_assertions) {
        printf("FAIL: %d assertions, fewer than the floor of %d\n",
               g_tests_run, min_assertions);
        return EXIT_FAILURE;
    }
    return g_tests_failed > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}

#define RUN_SUITE(name, tests, floor) \
    test_run_suite(name, tests, sizeof(tests) / sizeof(tests[0]), floor, argc, argv)

#endif /* TUIKIT_TEST_HELPERS_H */
