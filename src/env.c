/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-12 */
/* The edge of the drawing: what the process environment says about colour. */

#include "edge.h"
#include "internal.h"

int tui__env_colors(void) {
    return tui__colors_of(tui__getenv("TERM"), tui__getenv("COLORTERM"));
}

int tui__env_no_color(void) {
    const char *nc = tui__getenv("NO_COLOR");
    return nc && *nc ? 1 : 0;
}
