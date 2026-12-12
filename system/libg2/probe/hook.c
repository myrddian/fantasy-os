/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../internal.h"

/* The probe build's switch. Only build/libg2-core.o links this file: it installs a hook on the
 * test of every guarded span, so a probe can make the session lose the device at a chosen span
 * (plan Task 3, guard_refuses) without a second task, and a call at the start of each slot wait,
 * so a probe can change a list while g2_submit waits (plan Task 7A, list_changed). build/libg2.o
 * has no way to set either. */

static uint32_t fail_from; /* the first span that fails, counted from 1; 0 for none */
static uint32_t spans; /* the spans begun since the switch was set */

static Cons32DeviceStatus hook(Cons32DeviceStatus status)
{
    spans++;
    if (fail_from != 0 && spans >= fail_from) {
        return CONS32_DEVICE_CONFLICT;
    }
    return status;
}

void g2_probe_fail_from(uint32_t span)
{
    fail_from = span;
    spans = 0;
    g2_state.probe = hook;
}

static uint32_t before_at; /* the span, counted from 1, before which before_call runs */
static uint32_t before_count;
static void (*before_call)(void);

static void before(void)
{
    before_count++;
    if (before_count == before_at) {
        before_call();
    }
}

/* `call` runs, with interrupts on, just before the span-th guarded span from now tests the
 * device: a probe can hand the screen over at a chosen instant (plan Task 14, handover_race). */
void g2_probe_before_span(uint32_t span, void (*call)(void))
{
    before_at = span;
    before_count = 0;
    before_call = call;
    g2_state.probe_before = call != NULL ? before : NULL;
}

void g2_probe_on_wait(void (*call)(void))
{
    g2_state.probe_wait = call;
}

uint32_t g2_probe_spans(void)
{
    return spans;
}

bool g2_probe_settling(void)
{
    return gfx2_state.settling;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
