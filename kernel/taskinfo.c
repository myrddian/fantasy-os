/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include <string.h>

/* TaskInfo (spec/abi/kernel-v1.md#tasks-and-time), a copy of one task table entry, for the shell's
 * ps, and TaskMem (spec/abi/kernel-v2.md#memory-queries), one task's memory, for the memory map
 * viewer. Each is copied under the lock, so the copy is consistent, and then to the caller
 * without it. */

/* Copies entry id into out and returns 0, or -4 for an id out of range or a NULL out, or -1 for
 * a free entry, copying nothing. */
int32_t TaskInfo(int32_t id, KTaskInfo *out)
{
    KTaskInfo copy;

    if (id < 0 || id >= (int32_t)TASK_CAPACITY || out == NULL) {
        return KERR_INVALID;
    }
    kernel_lock();
    copy = kernel_task_table[id];
    kernel_unlock();
    if (copy.state == TASK_FREE) {
        return KERR_NOT_FOUND;
    }
    memcpy(out, &copy, sizeof copy);
    return 0;
}

/* Copies task id's first heap run, its program's for a thread of a program, its code block and
 * its stack slots into out and returns 0, or -4 for an id out of range or an out that is NULL or
 * not in RAM, or -1 for a free entry, copying nothing. */
int32_t TaskMem(int32_t id, KTaskMem *out)
{
    KTaskMem mem;
    Task *task;
    uint32_t slot = (uint32_t)id;

    if (id < 0 || id >= (int32_t)TASK_CAPACITY || out == NULL ||
        fs_check_buffer(out, sizeof *out) != 0) {
        return KERR_INVALID;
    }
    task = task_get(slot);
    kernel_lock();
    if (task->entry->state == TASK_FREE) {
        kernel_unlock();
        return KERR_NOT_FOUND;
    }
    mem.heap_base = task->owner->heap_base;
    mem.heap_pages = heap_task_pages(task->owner);
    mem.code_base = task->code_block;
    mem.code_pages = task->code_pages;
    kernel_unlock();
    mem.data_limit = slot_data_limit(slot);
    mem.data_base = mem.data_limit + SLOT_SIZE;
    mem.return_limit = slot_return_limit(slot);
    mem.return_base = mem.return_limit + SLOT_SIZE;
    memcpy(out, &mem, sizeof mem);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
