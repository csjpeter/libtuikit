/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* Fault injection for the tests, by the linker. */

#ifndef TUIKIT_FAULTS_H
#define TUIKIT_FAULTS_H

/*
 * Fault injection for the tests, by the linker: a test binary linked with
 * -Wl,--wrap=<function> for the functions below sends the library's calls
 * through these wrappers, which pass them on unchanged until a test arms a
 * failure.  The shipped library contains none of this.
 *
 * The raise() wrapper writes the coverage counters (in a coverage build)
 * before the signal is raised, so the lines a fatal-signal handler ran are
 * counted although the process dies of the signal.
 */

#include <stddef.h>

typedef enum {
    F_MALLOC, F_CALLOC, F_REALLOC, F_PIPE, F_FCNTL, F_TCGETATTR, F_TCSETATTR,
    F_POLL, F_READ, F_WRITE, F_SOCKETPAIR, F_PTHREAD_CREATE, F_READDIR, F_COUNT
} fault_fn;

/* Lets @p skip calls of @p fn through, then fails the next @p times calls
 * with errno @p err (the function's error return). */
void fault_arm(fault_fn fn, int skip, int times, int err);

/* tcgetattr succeeds but reports ICANON set: a terminal that silently
 * ignored part of a mode change. */
void fault_tcgetattr_lies(int skip, int times);

/* @p on: every poll() with a positive timeout returns at once, as if the
 * timeout had passed (a delay such as the ESC delay, run without a clock). */
void fault_poll_no_wait(int on);

/* Threads started through pthread_create() that have not returned yet
 * (a detached reader still running after its owner was freed). */
int fault_threads_running(void);

/* The spy: the way a peer learns that this process is about to block in a
 * call, instead of reading /proc for a sleeping state (any blocked call
 * looks the same there).  The @p skip calls of @p fn on @p fd are let
 * through, then the next one writes one byte to @p notify_fd as the process
 * enters it, and the spy is spent.  @p fn is F_POLL (the first descriptor
 * polled; only a poll that may block counts), F_READ or F_WRITE.  Armed in
 * the process that blocks; the peer calls fault_spy_wait() on the read end
 * of the same pipe.  fault_reset() disarms it. */
void fault_spy(fault_fn fn, int fd, int skip, int notify_fd);

/* Blocks until the spy's byte has come on @p fd.  0, or -1 when every
 * writer is gone without it (the process ended before it blocked). */
int fault_spy_wait(int fd);

/* Disarms everything. */
void fault_reset(void);

/* Calls of @p fn since the last reset. */
int fault_calls(fault_fn fn);

#endif /* TUIKIT_FAULTS_H */
