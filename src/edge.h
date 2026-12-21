/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-12 */
/* The library's edge: the terminal, the clock, files and the environment; not installed. */

#ifndef LIBTUIKIT_EDGE_H
#define LIBTUIKIT_EDGE_H

/*
 * Only the edge modules include this header: src/tty.c, src/term.c,
 * src/lineedit.c, src/timecheck.c, src/buf.c, src/readfile.c, src/env.c, src/fcdisk.c,
 * src/screen.c for the defaults of a new screen, and the two users of a
 * file, src/mddoc.c and src/scheme.c.  A module that renders or decides
 * includes src/internal.h alone, so a call to the clock, a descriptor or
 * the environment from it does not compile.
 */

#include <stddef.h>
#include <stdint.h>

#include <termios.h>

#include "tuikit/buf.h"

/* The raw-mode transformation of a termios state, as tui_tty_raw_enter(3)
 * documents it.  Used by tui_tty and tui_term alike. */
void tui__make_raw(struct termios *t, unsigned flags);

/* Applies @p want and reads it back; the terminal accepted it only if the
 * flags we changed read back as requested.  0, or -1 with errno (EIO when
 * the terminal silently ignored part of the change). */
int tui__apply_mode(int fd, const struct termios *want);

/* Puts the saved mode @p saved back on @p fd (tcsetattr(3), retried on
 * EINTR): 0, or -1 with errno.  The one restore of a mode outside the
 * signal handlers (tui_tty, tui_term, the password reads). */
int tui__restore_mode(int fd, const struct termios *saved);

/* write(2) of all @p n bytes, retrying on EINTR and polling on EAGAIN. */
int tui__write_all(int fd, const void *p, size_t n);

/* Milliseconds of a monotonic clock. */
int64_t tui__now_ms(void);

/* When a wait of @p timeout_ms started now ends, on the clock of
 * tui__now_ms(); -1 (no end) for a negative @p timeout_ms. */
int64_t tui__deadline(int64_t timeout_ms);

/* tui__esc_wait() at this moment: the one question a waiting loop asks the
 * clock.  tui__wait_ms(-1, 0, deadline) is 0 when @p deadline has passed
 * (src/timecheck.c). */
int tui__wait_ms(int64_t pending_since, int delay_ms, int64_t deadline);

/* The whole file @p path appended to @p out, when it holds at most @p max
 * bytes.  0, or -1 with errno (EFBIG over @p max, ENOMEM, or what open(2)
 * and read(2) say: ENOENT for a missing file, EISDIR for a directory,
 * EINVAL for a FIFO, a device or a socket); the one file reader of the
 * library (src/readfile.c). */
int tui__read_file(const char *path, size_t max, tui_buf *out);

/* getenv(3): the one reader of the process environment in the library
 * (code-design-model.md, "A system interface is wrapped once").  It is
 * defined in src/scheme.c, beside the scheme's own lookup of
 * $XDG_CONFIG_HOME and $HOME. */
const char *tui__getenv(const char *name);

/* The colour depth the environment advertises ($TERM and $COLORTERM, see
 * tui__colors_of()) and whether $NO_COLOR is set and not empty
 * (no-color.org): the defaults of a new screen (src/env.c). */
int tui__env_colors(void);
int tui__env_no_color(void);

#endif /* LIBTUIKIT_EDGE_H */
