/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* Program ends (spec/abi/kernel-v1.md#programs): when a program task ends, however it ends, its
 * exports are withdrawn, the threads it spawned end and its code block is freed, and a load it
 * left halfway in TaskRunWith, the file's pool run and the block being linked, is freed too
 * (load.c). */

/* Withdraws the exports of a program's block and ends every other live task that runs in it: a
 * thread the program spawned, whose entry lies in the block, ends with exit code -1 as TaskKill
 * would end it. A thread inside a file call cannot stop halfway, so it ends when the call
 * completes (fs.c), and it takes over the block, which is freed only when its last holder ends,
 * and the program's page runs (heap.c), which its buffer may lie in and which are freed when it
 * ends. One task at a time holds the file system lock and only its kill is deferred (fs.c), so
 * a program has at most one such holder. Every other thread is released at once, without a
 * switch; the running task, if it is one, switches away in task_end. So no task runs in the
 * block, or reads or writes a buffer in it or in the program's runs, once they are freed and can
 * be taken again. */
static void unload(Task *task, uint32_t block, uint32_t pages)
{
    uint32_t end = block + pages * PAGE_SIZE;
    bool held = false;
    uint32_t i;

    symbols_withdraw_range(block, end);
    for (i = 1; i < TASK_CAPACITY; i++) {
        Task *other = task_get(i);
        uint32_t entry = other->entry->entry;

        if (other == task || other->entry->state == TASK_FREE) {
            continue;
        }
        if (other->code_block == block) {
            held = true;
        } else if (entry >= block && entry < end) {
            if (fs_defer_kill(other)) {
                other->code_block = block;
                other->code_pages = pages;
                other->text_bytes = task->text_bytes;
                heap_task_hand_over(task, other);
                held = true;
            } else {
                task_release(other, -1);
            }
        }
    }
    if (!held) {
        PagesFree(block, pages);
    }
}

/* Unloads an ending task's program, and frees a load it left halfway. Called with the lock
 * held. */
void load_task_end(Task *task)
{
    uint32_t block = task->code_block;

    task->code_block = 0;
    if (block != 0) {
        unload(task, block, task->code_pages);
    }
    task->code_pages = 0;
    task->text_bytes = 0;
    if (task->load_block != 0) {
        PagesFree(task->load_block, task->load_pages);
        task->load_block = 0;
    }
    if (task->load_file != NULL) {
        PagesFree((uint32_t)task->load_file, task->load_file_pages);
        task->load_file = NULL;
    }
}

/* Whether a live task before index holds block, so the block is counted already. */
static bool counted(uint32_t index, uint32_t block)
{
    uint32_t i;

    for (i = 0; i < index; i++) {
        Task *other = task_get(i);

        if (other->entry->state != TASK_FREE && other->code_block == block) {
            return true;
        }
    }
    return false;
}

/* The pages of every code block, loaded or being linked, each counted once, for MemInfo. Called
 * with the lock held. */
uint32_t load_code_pages(void)
{
    uint32_t pages = 0;
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++) {
        Task *task = task_get(i);

        if (task->entry->state == TASK_FREE) {
            continue;
        }
        if (task->code_block != 0 && !counted(i, task->code_block)) {
            pages += task->code_pages;
        }
        pages += task->load_block != 0 ? task->load_pages : 0;
    }
    return pages;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
