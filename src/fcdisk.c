/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-12 */
/* The edge of the file chooser: the disk, the home directories and the local time zone. */

#define _DEFAULT_SOURCE

#include "edge.h"
#include "fcsource.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* A copy of the name of @p de (at most NAME_MAX bytes), or NULL. */
static char *copy_name(const struct dirent *de) {
    size_t n = strnlen(de->d_name, sizeof de->d_name);
    char *p = malloc(n + 1);
    if (p) snprintf(p, n + 1, "%s", de->d_name);
    return p;
}

/* The entry @p de of the open directory @p d into @p e: 0, or ENOMEM. */
static int read_entry(DIR *d, const struct dirent *de, tui__fc_entry *e) {
    struct stat st;
    memset(&st, 0, sizeof st);                           /* gone meanwhile: no type, no size */
    if (fstatat(dirfd(d), de->d_name, &st, 0) != 0)      /* a dangling link: the link itself */
        (void)fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW);
    e->name = copy_name(de);
    if (!e->name) return ENOMEM;
    e->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
    e->size = st.st_size;
    e->mtime = st.st_mtime;
    return 0;
}

static int is_dot(const char *name) {
    return !strcmp(name, ".") || !strcmp(name, "..");
}

/* Every entry of the open directory @p d into the growing *@p ent: 0, or ENOMEM. */
static int read_entries(DIR *d, tui__fc_entry **ent, int *n) {
    int cap = 0;
    const struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (is_dot(de->d_name)) continue;
        if (*n == cap) {
            int ncap = cap ? cap * 2 : 64;
            tui__fc_entry *g = realloc(*ent, (size_t)ncap * sizeof **ent);
            if (!g) return ENOMEM;
            *ent = g;
            cap = ncap;
        }
        if (read_entry(d, de, &(*ent)[*n]) != 0) return ENOMEM;
        (*n)++;
    }
    return 0;
}

static int disk_list(void *ctx, const char *dir, tui__fc_entry **ent, int *n) {
    (void)ctx;
    *ent = NULL;
    *n = 0;
    DIR *d = opendir(dir);
    if (!d) return errno;
    int err = read_entries(d, ent, n);
    closedir(d);
    if (err) {
        for (int i = 0; i < *n; i++) free((*ent)[i].name);
        free(*ent);
        *ent = NULL;
        *n = 0;
    }
    return err;
}

static int disk_cwd(void *ctx, char *out, size_t cap) {
    (void)ctx;
    return getcwd(out, cap) ? 0 : -1;
}

/* The home directory of the passwd entry of @p user ("": the caller's) into @p out. */
static int passwd_home(const char *user, char *out, size_t cap) {
    long sz = sysconf(_SC_GETPW_R_SIZE_MAX);
    size_t bufsz = sz > 0 ? (size_t)sz : 16384;
    char *buf = malloc(bufsz);
    if (!buf) return -1;
    struct passwd pw, *res = NULL;
    int rc = *user ? getpwnam_r(user, &pw, buf, bufsz, &res) : getpwuid_r(getuid(), &pw, buf, bufsz, &res);
    int ok = rc == 0 && res && res->pw_dir[0] == '/' &&
             (size_t)snprintf(out, cap, "%s", res->pw_dir) < cap;
    free(buf);
    return ok ? 0 : -1;
}

/* $HOME wins for the caller's own, as in a shell; then the passwd entry. */
static int disk_home(void *ctx, const char *user, char *out, size_t cap) {
    (void)ctx;
    const char *h = *user ? NULL : tui__getenv("HOME");
    if (h && h[0] == '/') return (size_t)snprintf(out, cap, "%s", h) < cap ? 0 : -1;
    return passwd_home(user, out, cap);
}

static void disk_local_time(void *ctx, time_t t, struct tm *out) {
    (void)ctx;
    memset(out, 0, sizeof *out);
    tzset();
    localtime_r(&t, out);
}

const tui__fc_source tui__fc_disk = {
    .list = disk_list,
    .cwd = disk_cwd,
    .home = disk_home,
    .local_time = disk_local_time,
    .ctx = NULL,
    .threaded = 1,
};
