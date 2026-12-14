/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-12 */
/* The port of the file chooser: where its directories, home and time come from; not installed. */

#ifndef LIBTUIKIT_FCSOURCE_H
#define LIBTUIKIT_FCSOURCE_H

/*
 * The file chooser decides; what it shows comes through this port.  The
 * real one (src/fcdisk.c) reads the disk on a reader thread, so that a slow
 * mount does not stop the keys; a test gives its own, synchronous or held
 * at will (code-design-model.md, "Seams in C": an object seam).
 */

#include <stddef.h>
#include <sys/types.h>
#include <time.h>

#include "tuikit/filechooser.h"

/* One entry of a directory: the name without the directory, whether it is a
 * directory (a link is what it points to; a dangling link a file), its size
 * in bytes and its modification time.  @c unknown: its facts could not be
 * read (a directory with read but no search right); then size and mtime
 * mean nothing, and is_dir is what the directory listing said. */
typedef struct {
    char  *name;
    int    is_dir;
    off_t  size;
    time_t mtime;
    int    unknown;
} tui__fc_entry;

typedef struct tui__fc_source {
    /* The entries of @p dir (with a trailing slash), "." and ".." left out,
     * in any order: 0 with a malloc'd array in *@p ent (each name malloc'd)
     * and its length in *@p n, or an errno value with nothing to free; a
     * directory that cannot be read to its end is an error, not a short list.
     * With @c threaded it runs on a reader thread: it touches nothing of
     * the chooser. */
    int (*list)(void *ctx, const char *dir, tui__fc_entry **ent, int *n);
    /* The working directory into @p out: 0, or -1 (the chooser starts at "/"). */
    int (*cwd)(void *ctx, char *out, size_t cap);
    /* The home directory of @p user ("": the caller's own) into @p out: 0,
     * or -1 when there is none or it does not fit. */
    int (*home)(void *ctx, const char *user, char *out, size_t cap);
    /* The local time of @p t, broken down, into @p out: 0, or -1 when it
     * cannot be told (a time out of range). */
    int (*local_time)(void *ctx, time_t t, struct tm *out);
    void *ctx;     /* given to every call; it and the source outlive every read started */
    int threaded;  /* 1: list() runs on a reader thread; 0: at once, in the caller */
} tui__fc_source;

/* The disk, the process's working directory and home, the local time zone:
 * what tui_filechooser_open() uses (src/fcdisk.c). */
extern const tui__fc_source tui__fc_disk;

/* What tui__filechooser_open_from() opens: tui_filechooser_open()'s
 * arguments and the source. */
typedef struct {
    const char           *title;
    tui_fc_mode           mode;
    const char           *start;
    const char           *filter;
    const tui__fc_source *source;   /* copied; NULL: tui__fc_disk */
} tui__fc_open_args;

/* tui_filechooser_open() with the source given (the tests give theirs). */
int tui__filechooser_open_from(tui_filechooser *fc, const tui__fc_open_args *a);

#endif /* LIBTUIKIT_FCSOURCE_H */
