/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// __builtin_switch_context (spec/lang/c-builtins-v1.md#context-switch) between main and a
// second context whose stacks are arrays in BSS. Each side counts its turns and keeps a value on
// its data stack across every switch: `acc * 3 + i + (switch, 0)` pushes `acc * 3 + i` before
// the switch and adds after it, so a stack that was not spilled and restored gives a wrong acc.
// Locals live in each side's frame on its own return stack.
//
// main switches 100 times, then once more so that task_b finishes its 100th turn. task_b then
// stores its result and switches back with save = 0, discarding its own context. Both counts
// must be 100 and both accumulators must match a run without switches.
// The halt check requires main's stacks balanced, so its context came back intact.
#include <stdint.h>

#define TURNS 100
#define WORDS 256

static uint32_t ctx_main[8];
static uint32_t ctx_b[8];
static uint32_t b_data[WORDS];
static uint32_t b_return[WORDS];
static volatile int turns_main;
static volatile int turns_b;
static volatile uint32_t result_b;

static void task_b(void)
{
    uint32_t acc = 1;
    int i;

    for (i = 0; i < TURNS; i++) {
        turns_b++;
        acc = acc * 5u + (uint32_t)i + (__builtin_switch_context(ctx_b, ctx_main), 0u);
    }
    result_b = acc;
    __builtin_switch_context(0, ctx_main);
}

/* A fresh context: an empty data stack, a return stack holding only the entry, FP at its base. */
static void make_context(uint32_t *ctx, void (*entry)(void))
{
    b_return[WORDS - 1] = (uint32_t)entry;
    ctx[0] = (uint32_t)&b_data[WORDS];
    ctx[1] = (uint32_t)&b_return[WORDS - 1];
    ctx[2] = (uint32_t)&b_return[WORDS];
    ctx[3] = (uint32_t)&b_data[0];
    ctx[4] = (uint32_t)&b_data[WORDS];
    ctx[5] = (uint32_t)&b_return[0];
    ctx[6] = (uint32_t)&b_return[WORDS];
    ctx[7] = 0;
}

int main(void)
{
    uint32_t acc = 2;
    uint32_t want_main = 2;
    uint32_t want_b = 1;
    int i;

    make_context(ctx_b, task_b);
    for (i = 0; i < TURNS; i++) {
        turns_main++;
        acc = acc * 3u + (uint32_t)i + (__builtin_switch_context(ctx_main, ctx_b), 0u);
    }
    __builtin_switch_context(ctx_main, ctx_b);
    for (i = 0; i < TURNS; i++) {
        want_main = want_main * 3u + (uint32_t)i;
        want_b = want_b * 5u + (uint32_t)i;
    }
    if (turns_main != TURNS || turns_b != TURNS) {
        return 0xBAD1;
    }
    if (acc != want_main) {
        return 0xBAD2;
    }
    if (result_b != want_b) {
        return 0xBAD3;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
