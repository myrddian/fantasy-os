/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#define WAIT_WORKSPACE (-2)

/* Runs while the supervisor has a session or serves a mounted disk on its own. */
static void wait_loop(Task *self, bool service_workspace)
{
    while (self->waiting_for != TASK_WAIT_NONE) {
        if (service_workspace && workspace_pending()) {
            kernel_unlock();
            workspace_service();
            kernel_lock();
        } else {
            self->entry->state = TASK_BLOCKED;
            Schedule();
        }
    }
}

/* Blocks until task id ends and returns its exit code. A free id gives the exit code its last
 * task left, -1 if none. Waiting for the idle task, for the caller or for an id out of range
 * returns -4, and so does a wait by the idle task, which must never block. */
static int32_t wait_for_task(int32_t id, bool service_workspace)
{
    Task *self;
    int32_t code;

    kernel_lock();
    self = sched_current();
    if (id <= IDLE_ID || id >= (int32_t)TASK_CAPACITY || id == (int32_t)self->entry->id ||
        self->entry->id == IDLE_ID) {
        kernel_unlock();
        return KERR_INVALID;
    }
    if (kernel_task_table[id].state == TASK_FREE) {
        code = kernel_task_table[id].exit_code;
    } else {
        self->waiting_for = id;
        wait_loop(self, service_workspace);
        code = self->wait_result;
    }
    kernel_unlock();
    return code;
}

int32_t TaskWait(int32_t id)
{
    return wait_for_task(id, false);
}

/* The loader installs the wait latch before the child becomes runnable. An exit followed by
 * task-id reuse cannot lose the code. */
int32_t task_wait_timed(int32_t id, uint32_t timeout_ms, bool *timed_out)
{
    Task *self = sched_current();
    uint32_t start = TimeMs();
    *timed_out = false;
    kernel_lock();
    while (self->waiting_for != TASK_WAIT_NONE && TimeMs() - start < timeout_ms) {
        TaskSleep(10);
    }
    if (self->waiting_for != TASK_WAIT_NONE) {
        *timed_out = true;
        TaskKill(id);
        wait_loop(self, false);
    }
    int32_t result = self->wait_result;
    kernel_unlock();
    return result;
}

void task_wait_session(int32_t id)
{
    wait_for_task(id, true);
}

void task_serve_workspace(void)
{
    Task *self = sched_current();

    kernel_lock();
    self->waiting_for = WAIT_WORKSPACE;
    wait_loop(self, true);
    kernel_unlock();
}

/* A timer tick can wake the supervisor while its session remains live. */
void task_wake_session(void)
{
    Task *task = task_get(KERNEL_ID);

    if (task->entry->state == TASK_BLOCKED && task->waiting_for != TASK_WAIT_NONE) {
        sched_ready(task);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
