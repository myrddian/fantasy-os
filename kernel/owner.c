/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* Which program owns a task (spec/abi/kernel-v2.md#page-runs). A task whose entry lies in a
 * program's code block is a thread of that program: the program owns its page runs (heap.c) and
 * its end ends the thread (unload.c), so the owner always outlives the task. A task spawned
 * through an export's shim counts as running the function the shim jumps to. */

/* The program task whose code block holds entry, or task itself when none does. A program task
 * owns itself. A thread that outlived its program in a file call (unload.c) holds the block and,
 * after task_disown, owns itself too, so a task spawned into that block meanwhile would be its
 * thread until it ends, which it does once the call completes. Called with the lock held, with a
 * window (kernel_window) halfway through the walk. */
Task *task_owner_of(uint32_t entry, Task *task)
{
    Task *other = task_get(1); /* the control blocks are one array, walked without a call each */
    uint32_t i;

    for (i = 1; i < TASK_CAPACITY; i++, other++) {
        uint32_t start = other->code_block;

        if (start != 0 && entry >= start && entry - start < other->code_pages * PAGE_SIZE &&
            other->owner == other && other->entry->state != TASK_FREE) {
            return other;
        }
        if (i == TASK_CAPACITY / 2u) {
            kernel_window(); /* the walk only reads, and no interrupt changes what it reads */
        }
    }
    return task;
}

/* Finds the program that called a page service. FP + 4 names the return address, including calls
 * through a shim. Kernel code falls back to the executing task's owner. The caller holds the lock.
 * See spec/abi/kernel-v2.md#page-runs and spec/abi/c-calling-v1.md#frames. */
Task *calling_program(uint32_t frame)
{
    return task_owner_of(*(const uint32_t *)(frame + 4u), sched_current()->owner);
}

/* Makes every task that task owned its own owner, so no owner names a free slot: a thread of the
 * program still in a file call (unload.c) ends on its own soon after. */
void task_disown(Task *task)
{
    Task *other = task_get(0);
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++, other++) {
        if (other->owner == task) {
            other->owner = other;
        }
    }
}

/* The function that the shim at address jumps to, or address when it is no live shim, so a task
 * spawned through another program's export runs, and is owned and ended, as that program's.
 * Called with the lock held, which the caller keeps until the task is made (task_spawn). */
uint32_t task_entry_of(uint32_t address)
{
    uint32_t index = (address - SHIM_BLOCK_START) / SHIM_SIZE;
    uint32_t target = address;

    if (address >= SHIM_BLOCK_START && address % SHIM_SIZE == 0 && index < symbols_count() &&
        symbols_table()[index].target != 0) {
        target = symbols_table()[index].target;
    }
    return target;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
