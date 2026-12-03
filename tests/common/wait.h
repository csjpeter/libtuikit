/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-11-29 */
/* The one helper the C tests wait with: a condition, polled, under a ceiling. */

#ifndef TUIKIT_WAIT_H
#define TUIKIT_WAIT_H

/*
 * Tests wait for a condition, not for a clock (policies/testing-model.md,
 * "Wait for a condition, not for a clock").  test_wait_for() polls
 * @p cond every TEST_WAIT_STEP_MS and returns the moment it holds; the
 * limit is only a generous ceiling, reached when something is broken.
 * Absence is never waited on the clock: wait for a later positive signal.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define TEST_WAIT_STEP_MS 10

static inline int64_t test_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Sleeps one poll step of a condition wait (not a wait of its own). */
static inline void test_wait_step(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

/* Polls @p cond (@p arg passed on) until it returns non-zero or
 * @p timeout_ms passes.  0 when it holds, -1 at the ceiling. */
static inline int test_wait_for(int (*cond)(void *), void *arg, int timeout_ms) {
    int64_t until = test_now_ms() + timeout_ms;
    for (;;) {
        if (cond(arg)) return 0;
        if (test_now_ms() >= until) return -1;
        test_wait_step(TEST_WAIT_STEP_MS);
    }
}

/* 1 when process @p pid is asleep (state S): blocked in a call such as
 * poll() or read(), the point a peer waits for before it types or signals. */
static inline int test_proc_asleep(pid_t pid) {
    char path[64], buf[512];
    snprintf(path, sizeof path, "/proc/%d/stat", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    const char *end = strrchr(buf, ')');      /* the name may hold spaces */
    return end && end[1] == ' ' && end[2] == 'S';
}

static inline int test_asleep_cond(void *pid) {
    return test_proc_asleep(*(pid_t *)pid);
}

/* Waits until @p pid is blocked in a call (test_proc_asleep). */
static inline int test_wait_asleep(pid_t pid, int timeout_ms) {
    return test_wait_for(test_asleep_cond, &pid, timeout_ms);
}

typedef struct {
    int fd;
    int bytes;
} test_input_wait;

static inline int test_input_cond(void *arg) {
    test_input_wait *w = arg;
    int n = 0;
    return ioctl(w->fd, FIONREAD, &n) == 0 && n >= w->bytes;
}

/* Waits until @p fd has at least @p bytes to read (typed keys that have
 * crossed the pseudo-terminal). */
static inline int test_wait_input(int fd, int bytes, int timeout_ms) {
    test_input_wait w = { fd, bytes };
    return test_wait_for(test_input_cond, &w, timeout_ms);
}

/*
 * A section that measures time starts only on a machine that has the
 * resources for it (policies/testing-model.md, "Timing tests wait for the
 * machine").  The load measured is the kernel's CPU pressure ("some avg10",
 * the percent of the last 10 s in which a task waited for a core): it follows
 * the machine within seconds, the load average only within minutes.  The
 * level of this project: below 60 %, where the sections still have their
 * two- to twentyfold margins.
 */
#define TEST_QUIET_PRESSURE 60.0
#define TEST_QUIET_CEILING_MS 100000

static inline double test_read_load(void *unused) {
    (void)unused;
    FILE *f = fopen("/proc/pressure/cpu", "r");
    if (!f) return -1;
    double some = -1;
    if (fscanf(f, "some avg10=%lf", &some) != 1) some = -1;
    fclose(f);
    return some;
}

typedef struct {
    double (*load)(void *);
    void *arg;
    double wanted, seen;
} test_quiet_wait;

static inline int test_quiet_cond(void *arg) {
    test_quiet_wait *w = arg;
    w->seen = w->load(w->arg);
    return w->seen >= 0 && w->seen < w->wanted;
}

/* The wait with its two log lines on @p log; the load comes from @p load.
 * 0 when quiet, -1 at @p ceiling_ms.  The suite's alarm is held meanwhile. */
static inline int test_wait_quiet(const char *section, double (*load)(void *), void *arg,
                                  double wanted, int ceiling_ms, FILE *log) {
    test_quiet_wait w = { load, arg, wanted, 0 };
    if (test_quiet_cond(&w)) return 0;
    fprintf(log, "waiting for a quiet machine before %s: load %.2f, wanted below %.2f\n",
            section, w.seen, wanted);
    fflush(log);
    unsigned left = alarm(0);
    int64_t t0 = test_now_ms();
    int rc = test_wait_for(test_quiet_cond, &w, ceiling_ms);
    if (left) alarm(left);
    if (rc == 0)
        fprintf(log, "quiet after %lld s: load %.2f, going on\n",
                (long long)((test_now_ms() - t0) / 1000), w.seen);
    else
        fprintf(log, "FAIL: machine overloaded: load %.2f, wanted below %.2f\n", w.seen, wanted);
    fflush(log);
    return rc;
}

static inline int wait_for_quiet_machine(const char *section) {
    return test_wait_quiet(section, test_read_load, NULL, TEST_QUIET_PRESSURE,
                           TEST_QUIET_CEILING_MS, stdout);
}

#endif /* TUIKIT_WAIT_H */
