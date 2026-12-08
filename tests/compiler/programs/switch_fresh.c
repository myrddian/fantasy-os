/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// A fresh context starts with its own IE (spec/lang/c-builtins-v1.md#context-switch). main runs
// with interrupts disabled and lets timer 0 raise IRQ source 0, which stays pending. It then
// switches to a hand-built context with IE = 1: return stack [fresh_entry], FP at the return
// stack's base, an empty data stack. The switch ends with IRET, so the pending interrupt is
// taken before fresh_entry's first instruction and the handler, a C __interrupt function
// installed with __builtin_setivec, has counted a tick when fresh_entry starts. fresh_entry
// waits for two more ticks with interrupts still on, then switches back. main was saved with
// IE = 0, so it resumes with IE = 0 although the switch ran with IE = 1: no further tick
// arrives while the source stays pending.
#include <cons32.h>
#include <stdint.h>

#define WORDS 256
#define SPIN 200000

static uint32_t ctx_main[8];
static uint32_t ctx_fresh[8];
static uint32_t fresh_data[WORDS];
static uint32_t fresh_return[WORDS];
static volatile int ticks;
static volatile int ticks_at_entry = -1;
static volatile int ticks_seen;

__interrupt void tick(void)
{
    *CONS32_IRQ_ACK = 1;
    ticks++;
}

static void fresh_entry(void)
{
    int n;

    ticks_at_entry = ticks;
    for (n = 0; n < SPIN && ticks < 3; n++) {
    }
    ticks_seen = ticks;
    __builtin_switch_context(ctx_fresh, ctx_main);
}

static void make_fresh(void)
{
    fresh_return[WORDS - 1] = (uint32_t)fresh_entry;
    ctx_fresh[0] = (uint32_t)&fresh_data[WORDS];
    ctx_fresh[1] = (uint32_t)&fresh_return[WORDS - 1];
    ctx_fresh[2] = (uint32_t)&fresh_return[WORDS];
    ctx_fresh[3] = (uint32_t)&fresh_data[0];
    ctx_fresh[4] = (uint32_t)&fresh_data[WORDS];
    ctx_fresh[5] = (uint32_t)&fresh_return[0];
    ctx_fresh[6] = (uint32_t)&fresh_return[WORDS];
    ctx_fresh[7] = 1;
}

/* Spins with interrupts disabled until source 0 is pending. */
static int wait_pending(void)
{
    int n;

    for (n = 0; n < SPIN; n++) {
        if ((*CONS32_IRQ_PENDING & 1u) != 0) {
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    int pending;
    int after;
    int n;

    __builtin_setivec(tick);
    make_fresh();
    *CONS32_TIMER_PERIOD(0) = 2000;
    *CONS32_IRQ_ENABLE = 1;
    __builtin_di();
    pending = wait_pending();
    __builtin_switch_context(ctx_main, ctx_fresh);
    after = ticks;
    for (n = 0; n < 20000; n++) {
    }
    pending = pending && (*CONS32_IRQ_PENDING & 1u) != 0;
    *CONS32_TIMER_PERIOD(0) = 0;
    *CONS32_IRQ_ENABLE = 0;
    *CONS32_IRQ_ACK = 1;
    if (!pending) {
        return 0xBAD1;
    }
    if (ticks_at_entry < 1) {
        return 0xBAD2;
    }
    if (ticks_seen < 3) {
        return 0xBAD3;
    }
    if (ticks != after) {
        return 0xBAD4;
    }
    if (ctx_fresh[7] != 1) {
        return 0xBAD5;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
