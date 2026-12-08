/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// asm: RDCTX 10
// asm: PAIRSET
#include <stdint.h>

#define STACK_WORDS 128

static uint32_t ctx_main[11];
static uint32_t ctx_worker[11];
static uint32_t data[STACK_WORDS];
static uint32_t returns[STACK_WORDS];
static uint32_t main_pair[3] = {0x20000, 0x20008, 0x20018};
static uint32_t worker_pair[3] = {0x30000, 0x30010, 0x30020};
static volatile uint32_t worker_status;

static int tuple_is(const uint32_t *tuple)
{
    return __builtin_rdctx(8) == tuple[0] && __builtin_rdctx(9) == tuple[1] &&
           __builtin_rdctx(10) == tuple[2];
}

static void worker(void)
{
    worker_status = tuple_is(ctx_worker + 8) ? 1 : 0xBAD1;
    __builtin_pairset(worker_pair);
    __builtin_switch_context_v5(ctx_worker, ctx_main);
    if (worker_status == 1) {
        worker_status = tuple_is(worker_pair) ? 2 : 0xBAD2;
    }
    __builtin_switch_context_v5(0, ctx_main);
}

static void init_worker(void)
{
    returns[STACK_WORDS - 1] = (uint32_t)worker;
    ctx_worker[0] = (uint32_t)&data[STACK_WORDS];
    ctx_worker[1] = (uint32_t)&returns[STACK_WORDS - 1];
    ctx_worker[2] = (uint32_t)&returns[STACK_WORDS];
    ctx_worker[3] = (uint32_t)&data[0];
    ctx_worker[4] = (uint32_t)&data[STACK_WORDS];
    ctx_worker[5] = (uint32_t)&returns[0];
    ctx_worker[6] = (uint32_t)&returns[STACK_WORDS];
    ctx_worker[8] = 0x40000;
    ctx_worker[9] = 0x40000;
    ctx_worker[10] = 0x40000;
}

int main(void)
{
    init_worker();
    __builtin_pairset(main_pair);
    uint32_t held = 0x122 + (__builtin_switch_context_v5(ctx_main, ctx_worker), 0x33);
    if (held != 0x155 || !tuple_is(main_pair) || worker_status != 1) {
        return 0xBAD3;
    }
    for (int i = 0; i < 3; i++) {
        if (ctx_main[8 + i] != main_pair[i] || ctx_worker[8 + i] != worker_pair[i]) {
            return 0xBAD4;
        }
    }
    __builtin_switch_context_v5(ctx_main, ctx_worker);
    return tuple_is(main_pair) && worker_status == 2 ? 0x600D : 0xBAD5;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
