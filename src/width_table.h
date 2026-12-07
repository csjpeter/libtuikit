/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-10-03 */
/* Declares the generated table of code-point display widths. */

#ifndef LIBTUIKIT_WIDTH_TABLE_H
#define LIBTUIKIT_WIDTH_TABLE_H

/* The table (sorted, non-overlapping ranges of code points whose width is 0
 * or 2) and its search, generated into width_table.c by tools/gen-width.c. */

#include <stdint.h>

/* The width of a code point that is not a control: 0, 1 or 2. */
int tui__width_lookup(uint32_t cp);

#endif /* LIBTUIKIT_WIDTH_TABLE_H */
