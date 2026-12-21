/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-29 */
/* The one helper the C tests wait with: a condition, polled, with no limit of its own. */

#ifndef TUIKIT_WAIT_H
#define TUIKIT_WAIT_H

/*
 * A wait is for an event or a state and has no limit of its own
 * (policies/test-strategies-model.md, pattern 3): the one hang limit of the
 * test (TEST_HANG_S, test_helpers.h) ends a wait that never ends and names
 * it.  A wait ends at once, failing, when its event can no longer come.
 * Absence is never waited on the clock: wait for a later positive signal.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define TEST_WAIT_STEP_MS 10

/* What the running test waits for, for the message of the hang limit. */
__attribute__((unused)) static const char *g_wait_what;
__attribute__((unused)) static const char *g_wait_file;
__attribute__((unused)) static int g_wait_line;

static inline void test_waiting(const char *what, const char *file, int line) {
    g_wait_file = file;
    g_wait_line = line;
    g_wait_what = what;
}

/* Ends the note of a wait; passes its result on, errno untouched. */
static inline int test_waited(int result) {
    g_wait_what = NULL;
    return result;
}

#define TEST_WAIT_(what, call) \
    (test_waiting(what, __FILE__, __LINE__), test_waited(call))

/* Sleeps one poll step of a condition wait (not a wait of its own). */
static inline void test_wait_step(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

/* Polls @p cond (@p arg passed on) until it returns non-zero: 0 when it
 * holds, -1 as soon as it returns a negative value (it can no longer come). */
static inline int test_wait_for(int (*cond)(void *), void *arg) {
    for (;;) {
        int r = cond(arg);
        if (r) return r > 0 ? 0 : -1;
        test_wait_step(TEST_WAIT_STEP_MS);
    }
}
#define test_wait_for(cond, arg) \
    TEST_WAIT_("the condition " #cond, (test_wait_for)(cond, arg))

/* The state letter of process @p pid in /proc (S: asleep), 0 when it is gone. */
static inline char test_proc_state(pid_t pid) {
    char path[64], buf[512];
    snprintf(path, sizeof path, "/proc/%d/stat", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    const char *end = strrchr(buf, ')');      /* the name may hold spaces */
    if (!end || end[1] != ' ') return 0;
    return end[2];
}

/* 1 when process @p pid is asleep: blocked in a call such as poll() or
 * read(), the point a peer waits for before it types or signals. */
static inline int test_proc_asleep(pid_t pid) {
    return test_proc_state(pid) == 'S';
}

static inline int test_asleep_cond(void *pid) {
    char state = test_proc_state(*(pid_t *)pid);
    if (!state || state == 'Z' || state == 'X') return -1;
    return state == 'S';
}

/* Waits until @p pid is blocked in a call; -1 when it has ended. */
static inline int test_wait_asleep(pid_t pid) {
    return (test_wait_for)(test_asleep_cond, &pid);
}
#define test_wait_asleep(pid) \
    TEST_WAIT_("process " #pid " asleep", (test_wait_asleep)(pid))

typedef struct {
    int fd;
    int bytes;
} test_input_wait;

static inline int test_input_cond(void *arg) {
    test_input_wait *w = arg;
    int n = 0;
    if (ioctl(w->fd, FIONREAD, &n) != 0) return -1;
    if (n >= w->bytes) return 1;
    struct pollfd p = { .fd = w->fd, .events = POLLIN, .revents = 0 };
    return poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLNVAL)) ? -1 : 0;
}

/* Waits until @p fd has at least @p bytes to read (typed keys that have
 * crossed the pseudo-terminal); -1 when the writer is gone. */
static inline int test_wait_input(int fd, int bytes) {
    test_input_wait w = { fd, bytes };
    return (test_wait_for)(test_input_cond, &w);
}
#define test_wait_input(fd, bytes) \
    TEST_WAIT_("input on " #fd, (test_wait_input)(fd, bytes))

#endif /* TUIKIT_WAIT_H */
