/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "guest_trap.h"

#include <cons32.h>
#include <kernel.h>

#define DIVIDE_REASON 9u
#define DIVIDE_OPCODE_OFFSET 4u

static LispWorld *trap_world;
static LispProcess *trap_process;
static LispFrame *trap_frame;
static uint32_t trap_pc;

static int32_t audited_divide(int32_t left, int32_t right)
{
    return left / right;
}

/* Verify the complete CONS-32 C leaf, including the compiler's retained left
 * operand and single divisor load. The fault and recovery both live in ELF text. */
static uint32_t divide_address(void)
{
    static const uint8_t expected[] = {
        0x2B, 0x00, /* OVER: left, a parameter left on the data stack (ADR 0034) */
        0x2B, 0x00, /* OVER: right */
        0x22, 0x00, /* DIV */
        0x4A, 0x02, /* PUT 2: the quotient over left */
        0x03, 0x00, /* DROP: right */
        0x11, 0x00, /* RET */
    };
    const uint8_t *text = (const uint8_t *)&audited_divide;
    for (uint32_t i = 0; i < sizeof expected; i++) {
        if (text[i] != expected[i]) {
            return 0;
        }
    }
    return (uint32_t)(text + DIVIDE_OPCODE_OFFSET);
}

static void resume_process(LispWorld *world, LispProcess *process)
{
    lisp_store(world, &process->specials, world->specials);
    process->error = "division-by-zero";
    world->error = NULL;
    world->specials = world->dispatch_specials;
    world->dispatch_specials = LISP_NIL;
    world->execution->active = LISP_NO_PROCESS;
    lisp_queue_top(world);
}

static void recovered_divide(void)
{
    LispWorld *world = trap_world;
    LispProcess *process = trap_process;
    KTrapResult result;
    if (TrapTake(&result) != 0 || world == NULL || process == NULL ||
        result.reason != DIVIDE_REASON || result.pc != trap_pc ||
        process->frame != trap_frame || world->resume_trap == NULL) {
        TaskExit(1);
    }
    trap_world = NULL;
    trap_process = NULL;
    trap_frame = NULL;

    Print("Native divide recovered in task %d at %08x (reason %u).\n",
          TaskId(), result.pc, result.reason);
    resume_process(world, process);
    world->resume_trap(world);
    TaskExit(1);
}

static bool ready_to_guard(LispWorld *world, LispProcess *process)
{
    return world->resume_trap != NULL && world->root_count == 0 && process->id == 0 &&
           world->execution->active == 0 && process->state == LISP_RUNNING && trap_world == NULL;
}

void lisp_guest_divide(LispWorld *world, LispProcess *process, LispFrame *frame, LispValue args)
{
    LispValue dividend, divisor;
    if (!lisp_take(world, &args, &dividend) || !lisp_take(world, &args, &divisor) ||
        args != LISP_NIL || ((dividend | divisor) & 3u) != 0) {
        lisp_error(world, "type-error: native divide expects two fixnums");
        return;
    }
    if (divisor == lisp_fixnum(0) && !ready_to_guard(world, process)) {
        lisp_error(world, "division-by-zero");
        return;
    }
    int32_t left = lisp_number(dividend), right = lisp_number(divisor);
    bool guarded = ready_to_guard(world, process);
    if (guarded) {
        KTrapGuard guard;
        guard.pc = divide_address();
        guard.recovery_entry = (uint32_t)&recovered_divide;
        guard.reason_mask = 1u << DIVIDE_REASON;
        trap_world = world;
        trap_process = process;
        trap_frame = frame;
        trap_pc = guard.pc;
        if (guard.pc == 0 || TrapGuard(&guard) != 0) {
            trap_world = NULL;
            trap_process = NULL;
            trap_frame = NULL;
            lisp_error(world, "program-error: native divide guard unavailable");
            return;
        }
    }
    int32_t result = audited_divide(left, right);
    if (guarded) {
        int32_t status = TrapGuard(NULL);
        trap_world = NULL;
        trap_process = NULL;
        trap_frame = NULL;
        if (status != 0) {
            lisp_error(world, "program-error: native divide guard disarm failed");
            return;
        }
    }
    if (result < LISP_FIX_MIN || result > LISP_FIX_MAX) {
        lisp_error(world, "fixnum-overflow");
    } else {
        lisp_return_frame(world, process, lisp_fixnum(result));
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
