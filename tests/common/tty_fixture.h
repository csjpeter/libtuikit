/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* A pseudo-terminal pair for in-process tests. */

#ifndef TUIKIT_TTY_FIXTURE_H
#define TUIKIT_TTY_FIXTURE_H

/*
 * A pseudo-terminal pair for in-process tests: the code under test works on
 * the slave, the test plays the terminal on the master -- types into it and
 * reads what was written.  No terminal emulation here; for that the PTY
 * suites use libptytest.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "wait.h"

typedef struct {
    int master;
    int slave;
} TPair;

static inline int tpair_resize(TPair *p, int rows, int cols) {
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    return ioctl(p->master, TIOCSWINSZ, &ws);
}

/* A fixture that cannot be created fails the test (policies/testing-model.md):
 * the caller ASSERTs the result. */
static inline int tpair_open(TPair *p, int rows, int cols) {
    p->master = p->slave = -1;
    if (openpty(&p->master, &p->slave, NULL, NULL, NULL) != 0) return -1;
    return tpair_resize(p, rows, cols);
}

static inline void tpair_close_master(TPair *p) {
    if (p->master >= 0) close(p->master);
    p->master = -1;
}

static inline void tpair_close(TPair *p) {
    tpair_close_master(p);
    if (p->slave >= 0) close(p->slave);
    p->slave = -1;
}

/* Types @p s into the terminal, as a user would. */
static inline void tpair_type(TPair *p, const char *s) {
    size_t n = strlen(s);
    while (n > 0) {
        ssize_t w = write(p->master, s, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return;
        }
        s += w;
        n -= (size_t)w;
    }
}

/* Types @p s from a child process as soon as the terminal is in raw mode
 * (canonical input off), the way a user types after the program has
 * started reading.  Typed earlier, the line discipline would echo the keys
 * and act on Ctrl-C itself.  Returns the child's pid, -1 on failure; the
 * child exits 1 if raw mode never came. */
typedef struct {
    int slave;
    pid_t parent;
} tpair_raw_wait;

static inline int tpair_is_raw(void *p) {
    const tpair_raw_wait *w = p;
    if (getppid() != w->parent) return -1;      /* the test is gone */
    struct termios t;
    return tcgetattr(w->slave, &t) == 0 && !(t.c_lflag & ICANON);
}

static inline pid_t tpair_type_when_raw(TPair *p, const char *s) {
    tpair_raw_wait w = { p->slave, getpid() };
    pid_t pid = fork();
    if (pid != 0) return pid;
    if (test_wait_for(tpair_is_raw, &w) != 0) _exit(1);
    tpair_type(p, s);
    _exit(0);
}

/* Reads what was written to the terminal until @p needle appears; @p buf
 * receives everything read (NUL-terminated, truncated to @p size).  0 when
 * found, -1 when the output ended first. */
static inline int tpair_read_until(TPair *p, const char *needle, char *buf,
                                   size_t size) {
    size_t len = 0;
    buf[0] = '\0';
    for (;;) {
        if (strstr(buf, needle)) return 0;
        struct pollfd pfd = { .fd = p->master, .events = POLLIN, .revents = 0 };
        int r = poll(&pfd, 1, -1);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        char tmp[512];
        ssize_t n = read(p->master, tmp, sizeof(tmp));
        if (n <= 0) return -1;
        size_t take = (size_t)n;
        if (len + take + 1 > size) take = size - len - 1;
        memcpy(buf + len, tmp, take);
        len += take;
        buf[len] = '\0';
    }
}
#define tpair_read_until(p, needle, buf, size) \
    TEST_WAIT_("the output " #needle, (tpair_read_until)(p, needle, buf, size))

/* Everything written to the terminal so far, without waiting for silence:
 * writes a mark of its own behind it and reads until the mark.  The kernel
 * keeps the order, so what is before the mark is complete.  Call it when the
 * writer has returned, stopped or exited.  The length put into @p buf
 * (NUL-terminated, truncated to @p size), -1 when the mark never came. */
static inline int tpair_drain(TPair *p, char *buf, size_t size) {
    static const char mark[] = "\x02<drained>\x03";
    char all[16384];
    buf[0] = '\0';
    if (write(p->slave, mark, sizeof(mark) - 1) != (ssize_t)(sizeof(mark) - 1)) return -1;
    if (tpair_read_until(p, mark, all, sizeof(all)) != 0) return -1;
    size_t len = (size_t)(strstr(all, mark) - all);
    if (len + 1 > size) len = size - 1;
    memcpy(buf, all, len);
    buf[len] = '\0';
    return (int)len;
}

#endif /* TUIKIT_TTY_FIXTURE_H */
