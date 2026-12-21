/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-21 */
/* The mock of the library's time check, see timecheck_mock.h. */

#include "timecheck_mock.h"

#include "internal.h"

int64_t __real_tui__deadline(int64_t timeout_ms);
int __real_tui__wait_ms(int64_t pending_since, int delay_ms, int64_t deadline);
int64_t __wrap_tui__deadline(int64_t timeout_ms);
int __wrap_tui__wait_ms(int64_t pending_since, int delay_ms, int64_t deadline);

static tc_answer g_esc, g_dl;
static int g_esc_delay = -1;
static int64_t g_timeout = -1;

void tc_reset(void) {
    g_esc = g_dl = TC_REAL;
    g_esc_delay = -1;
    g_timeout = -1;
}

void tc_esc(tc_answer a) { g_esc = a; }
void tc_deadline(tc_answer a) { g_dl = a; }
int tc_esc_delay(void) { return g_esc_delay; }
int64_t tc_timeout(void) { return g_timeout; }

int64_t __wrap_tui__deadline(int64_t timeout_ms) {
    if (timeout_ms >= 0) g_timeout = timeout_ms;
    return __real_tui__deadline(timeout_ms);
}

/* Before: the whole ESC delay is left, and a deadline is as if there were
 * none.  After: the delay or the deadline has run out. */
int __wrap_tui__wait_ms(int64_t pending_since, int delay_ms, int64_t deadline) {
    if (pending_since >= 0) g_esc_delay = delay_ms;
    if (pending_since >= 0 && g_esc == TC_AFTER) return TUI__ESC_EXPIRED;
    if (deadline >= 0 && g_dl == TC_AFTER) return 0;
    if (g_dl == TC_BEFORE) deadline = -1;
    if (pending_since >= 0 && g_esc == TC_BEFORE) return delay_ms;
    return __real_tui__wait_ms(pending_since, delay_ms, deadline);
}
