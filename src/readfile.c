/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* The edge of the document box: a whole file read into memory, bounded in size. */

#define _POSIX_C_SOURCE 200809L

#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int tui__read_file(const char *path, size_t max, tui_buf *out) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    char chunk[4096];
    int err = 0;
    for (;;) {
        ssize_t r = read(fd, chunk, sizeof chunk);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) {
            err = r < 0 ? errno : 0;     /* a directory is EISDIR here */
            break;
        }
        if (out->len + (size_t)r > max) {
            err = EFBIG;
            break;
        }
        if (tui_buf_append(out, chunk, (size_t)r) != 0) {
            err = ENOMEM;
            break;
        }
    }
    close(fd);
    if (err) {
        errno = err;
        return -1;
    }
    return 0;
}
