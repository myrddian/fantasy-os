/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"
#include "seq_internal.h"
#include "pipe.h"
#include "timing.h"
#include "vcon.h"

/* A task's end (spec/abi/kernel-v1.md#tasks-and-time): exit, kill and the release that frees what
 * the task held. An end walks the task table, the consoles and the task's page runs several
 * times, about 36,000 clocks in all, so it opens a window (kernel_window) between its steps: the
 * interrupts pending then are served, and no other task runs until the end is done, so none sees
 * the task half ended. The task is marked ending first, so a wake that an interrupt brings it in
 * a window is dropped (queue.c). make bench-console measures the steps. */

static void wake_waiters(int32_t id, int32_t code)
{
    Task *task = task_get(0); /* the control blocks are one array */
    uint32_t i;

    for (i = 0; i < TASK_CAPACITY; i++, task++) {
        if (task->waiting_for == id) {
            task->waiting_for = TASK_WAIT_NONE;
            task->wait_result = code;
            if (task_blocked(task)) {
                sched_ready(task);
            }
        }
        if (i == TASK_CAPACITY / 2u - 1u) {
            kernel_window(); /* a waiter woken already is ready, as after the walk */
        }
    }
}

/* The release's first step: task leaves the scheduler and every wait list and gives up its sound,
 * graphics and pipes, so nothing an interrupt does in a later window reaches it. */
static void detach(Task *task, int32_t code)
{
    task->ending = true;
    disk_waiter_end(task);
    sched_remove(task);
#if __CONS32_PROFILE__
    alarm_task_end(task);
    event_task_end(task);
    seq_task_end(task);
    disk_file_task_end(task);
#endif
    trap_task_release(task);
    pair_task_release(task);
    sound_task_end(task);
    kernel_window(); /* a key served here finds the task's display as it was before the end */
    graphics_task_end(task);
    kernel_window();
    pipe_task_end(task, code);
}

/* Ends task with code without switching: it leaves the scheduler, its program is unloaded (which
 * may end its threads the same way, or hand its block and runs to one in a file call), its pages
 * return to the pool, it gives up the file system lock if it holds it, the consoles it made are
 * freed, it gives up the foreground if it has it, its entry is freed and its waiters wake.
 * Called with the lock held, which it keeps throughout, with windows between the steps. */
void task_release(Task *task, int32_t code)
{
    KTaskEntry *entry = task->entry;

    if (task == task_get(IDLE_ID)) {
        Panic("the idle task ended");
    }
    detach(task, code);
    kernel_window();
    load_task_end(task);
    kernel_window();
    heap_task_destroy(task);
    fs_task_end(task);
    kernel_window();
    vcon_task_end(task);
    kernel_window();
    input_task_end(task);
    kernel_window();
    entry->state = TASK_FREE;
    entry->heap_pages = 0;
    task_disown(task);
    kernel_window();
    entry->exit_code = code;
    task->waiting_for = TASK_WAIT_NONE;
    wake_waiters((int32_t)entry->id, code);
}

/* Ends task with code. If that ended the running task, which may also be one of the program's
 * threads that killed it, it switches away for good. Called with the lock held. */
void task_end(Task *task, int32_t code)
{
    task_release(task, code);
    if (sched_current()->entry->state == TASK_FREE) {
        sched_leave();
    }
    sched_preempt();
}

void TaskExit(int32_t code)
{
    kernel_lock();
    task_end(sched_current(), code);
}

/* Whether task id is the kernel task, the one boot spawned to run KernelMain, which restarts
 * the shell. Once it has ended, a later task that takes its id is an ordinary task. */
static bool is_kernel_task(int32_t id)
{
    return id == KERNEL_ID && kernel_task_table[id].entry == (uint32_t)&KernelMain;
}

/* Ends task id with exit code -1. Returns 0, -4 for the idle task, the kernel task or a hold's
 * save task (graphics_worker.c), or -1 for an id that is out of range or free. Killing the caller
 * does not return. A task inside a file call ends when the call completes (fs.c). */
int32_t TaskKill(int32_t id)
{
    if (id == IDLE_ID) {
        return KERR_INVALID;
    }
    if (id < 0 || id >= (int32_t)TASK_CAPACITY) {
        return KERR_NOT_FOUND;
    }
    kernel_lock();
    if (kernel_task_table[id].state == TASK_FREE) {
        kernel_unlock();
        return KERR_NOT_FOUND;
    }
    if (is_kernel_task(id) || workspace_run_worker(id) || graphics_hold_worker(id)) {
        kernel_unlock();
        return KERR_INVALID;
    }
    if (!fs_defer_kill(task_get((uint32_t)id))) {
        task_end(task_get((uint32_t)id), -1);
    }
    kernel_unlock();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
