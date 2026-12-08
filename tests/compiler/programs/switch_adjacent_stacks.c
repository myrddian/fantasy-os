/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// __builtin_switch_context between two contexts whose data stacks are adjacent, as the kernel's
// stack slots are (spec/lang/c-builtins-v1.md#context-switch): one's DS_BASE is the other's
// DS_LIMIT. task_one switches with an empty data stack, so its DSP equals its DS_BASE, which is
// task_two's DS_LIMIT. The sequence keeps a floor entry below that DSP while the new DS_LIMIT is
// in force, so it never pushes at it, which would trap with reason 2.
// main starts task_one, task_one starts task_two, task_two switches back, and task_one returns
// to main with save = 0.
#include <stdint.h>

#define WORDS 128

static uint32_t ctx_main[8];
static uint32_t ctx_one[8];
static uint32_t ctx_two[8];
static uint32_t data[2][WORDS]; /* data[0] ends where data[1] starts */
static uint32_t returns[2][WORDS];
static volatile int steps;

static void task_two(void)
{
    steps = steps * 10 + 2;
    __builtin_switch_context(ctx_two, ctx_one);
}

static void task_one(void)
{
    steps = steps * 10 + 1;
    __builtin_switch_context(ctx_one, ctx_two);
    steps = steps * 10 + 3;
    __builtin_switch_context(0, ctx_main);
}

static void make_context(uint32_t *ctx, int slot, void (*entry)(void))
{
    returns[slot][WORDS - 1] = (uint32_t)entry;
    ctx[0] = (uint32_t)&data[slot][WORDS];
    ctx[1] = (uint32_t)&returns[slot][WORDS - 1];
    ctx[2] = (uint32_t)&returns[slot][WORDS];
    ctx[3] = (uint32_t)&data[slot][0];
    ctx[4] = (uint32_t)&data[slot][WORDS];
    ctx[5] = (uint32_t)&returns[slot][0];
    ctx[6] = (uint32_t)&returns[slot][WORDS];
    ctx[7] = 0;
}

int main(void)
{
    make_context(ctx_one, 0, task_one);
    make_context(ctx_two, 1, task_two);
    if (ctx_one[4] != ctx_two[3]) {
        return 0xBAD1;
    }
    __builtin_switch_context(ctx_main, ctx_one);
    if (steps != 123) {
        return 0xBAD2;
    }
    if (ctx_one[0] != ctx_one[4]) {
        return 0xBAD3; /* task_one switched with an empty data stack */
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
