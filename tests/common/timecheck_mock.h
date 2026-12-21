/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-21 */
/* The mock of the library's time check: a test says whether a time has come. */

#ifndef TUIKIT_TIMECHECK_MOCK_H
#define TUIKIT_TIMECHECK_MOCK_H

/*
 * The mock of tui__deadline() and tui__wait_ms() (src/timecheck.c), linked
 * with --wrap into the suites that test a rule about time
 * (policies/test-strategies-model.md, pattern 5).  Unarmed, the real
 * functions answer.
 */

#include <stdint.h>

typedef enum {
    TC_REAL,     /* the real check answers */
    TC_BEFORE,   /* the time has not come */
    TC_AFTER     /* the time has passed */
} tc_answer;

/* Every answer real again, the records cleared. */
void tc_reset(void);

/* The answer for the ESC delay of a held sequence. */
void tc_esc(tc_answer a);

/* The answer for the end of the caller's own timeout. */
void tc_deadline(tc_answer a);

/* The ESC delay last asked about, -1 for none. */
int tc_esc_delay(void);

/* The timeout the last limited wait was started with, -1 for none. */
int64_t tc_timeout(void);

#endif /* TUIKIT_TIMECHECK_MOCK_H */
