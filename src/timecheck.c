/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (c) 2026 Peter Csaszar (Császár Péter) */
/* Created: 2026-12-21 */
/* The one place where a wait of the library asks the clock whether its time has come. */

/*
 * policies/test-strategies-model.md, pattern 5: every rule about time (the
 * ESC delay, the timeout of a wait, the idle timeout of a line read) asks
 * these two functions, and a unit test replaces them with a mock that
 * answers before or after.  A unit of its own, so that the test can.
 */

#include "edge.h"
#include "internal.h"

int64_t tui__deadline(int64_t timeout_ms) {
    return timeout_ms >= 0 ? tui__now_ms() + timeout_ms : -1;
}

int tui__wait_ms(int64_t pending_since, int delay_ms, int64_t deadline) {
    return tui__esc_wait(tui__now_ms(), pending_since, delay_ms, deadline);
}
