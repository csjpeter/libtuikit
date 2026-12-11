/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-11 */
/* The edge of the document box: a whole file read into memory, bounded in size. */

#define _POSIX_C_SOURCE 200809L

#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* Opens @p path only when it is a regular file; the descriptor, or -1 with
 * errno.  O_NONBLOCK keeps a FIFO from blocking the open, O_NOCTTY keeps a
 * terminal from becoming the controlling one; neither is read: anything but
 * a regular file is EISDIR (a directory) or EINVAL (a FIFO, a device, a
 * socket), so a read never waits for a writer or for keys.  The flag is
 * cleared before the read. */
static int open_regular(const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return -1;
    struct stat st;
    int err = 0, fl = 0;
    if (fstat(fd, &st) != 0) err = errno;
    else if (!S_ISREG(st.st_mode)) err = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
    else if ((fl = fcntl(fd, F_GETFL)) < 0 || fcntl(fd, F_SETFL, fl & ~O_NONBLOCK) != 0) err = errno;
    if (err) {
        close(fd);
        errno = err;
        return -1;
    }
    return fd;
}

int tui__read_file(const char *path, size_t max, tui_buf *out) {
    int fd = open_regular(path);
    if (fd < 0) return -1;
    char chunk[4096];
    int err = 0;
    for (;;) {
        ssize_t r = read(fd, chunk, sizeof chunk);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) {
            err = r < 0 ? errno : 0;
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
