/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* Managed pair bindings pin program-owned data runs for individual task contexts. The pair
 * tuple itself can also be changed directly by native code, so pin state comes from the kernel's
 * binding. These operations hold the kernel lock across each change to either state. */

static void pair_tuple(uint32_t *tuple, uint32_t base, uint32_t end)
{
    tuple[0] = base;
    tuple[1] = end;
    tuple[2] = end;
}

void pair_reset_context(uint32_t *context)
{
    uint32_t empty = slot_data_limit(0);

    pair_tuple(&context[CONTEXT_PAIR_BASE], empty, empty);
}

bool pair_run_pinned(uint32_t base)
{
    for (uint32_t id = 0; id < TASK_CAPACITY; id++) {
        if (task_get(id)->pair_base == base) {
            return true;
        }
    }
    return false;
}

/* Clears the kernel pin and the saved context before the caller releases the task's pages.
 * If the task is running, also retire the live tuple before releasing its own or its owner's
 * runs. A thread deferred in a file call reaches this only when it actually ends. */
void pair_task_release(Task *task)
{
    task->pair_base = 0;
    pair_reset_context(task->context);
    if (task == sched_current()) {
        __builtin_pairset(&task->context[CONTEXT_PAIR_BASE]);
    }
}

static int32_t configure(Task *task, Task *program, uint32_t base)
{
    uint32_t tuple[3];

    if (program != task->owner) {
        return KERR_INVALID;
    }
    if (base == 0) {
        uint32_t empty = slot_data_limit(0);
        pair_tuple(tuple, empty, empty);
    } else {
        uint32_t pages = heap_pair_pages(program, base);

        if (pages == 0) {
            return KERR_INVALID;
        }
        if (task->pair_base != 0 && task->pair_base != base) {
            return KERR_BUSY;
        }
        pair_tuple(tuple, base, base + pages * PAGE_SIZE);
    }

    __builtin_pairset(tuple);
    task->pair_base = base;
    return 0;
}

int32_t PairArenaConfigure(uint32_t base)
{
    uint32_t frame = __builtin_rdctx(6);
    int32_t result;

    kernel_lock();
    result = configure(sched_current(), calling_program(frame), base);
    kernel_unlock();
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
