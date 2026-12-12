/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

/* The save task, HOLD (spec/abi/kernel-v6.md#the-hold-key). The input interrupt cannot copy
 * 2.2 MiB, and making a task there would keep interrupts off for its whole set-up, so GraphicsLend
 * makes HOLD in the lender's call, at system priority, and the hold key only readies it. HOLD
 * parks until a hold waits for it, makes the save, and parks again; once nothing is lent,
 * borrowed or held and no save waits, it ends. TaskKill refuses it. Called with the lock held.
 *
 * A wake readies HOLD only while it is parked. During a save HOLD also blocks for a frame or the
 * Blitter, on wait lists that use the ready-queue link (timing/events.c), and sleeps a tick at a
 * time: a wake there would put it on the ready queue while a list still holds it. It needs none
 * then, since it looks for the next save, under the lock, before it parks. */

static Task *worker; /* the save task, or NULL */
static bool parked;  /* it sleeps in next_save, on no list, until a wake */

Task *hold_worker_task(void)
{
    return worker;
}

bool graphics_hold_worker(int32_t id)
{
    return worker != NULL && id == (int32_t)worker->entry->id;
}

/* HOLD's end other than its own, which only a trap can bring, since TaskKill refuses it: the
 * next GraphicsLend makes another. hold_task_end drops the holds it was at work on. */
void hold_worker_end(const Task *task)
{
    if (task == worker) {
        worker = NULL;
        parked = false;
    }
}

void hold_worker_wake(void)
{
    if (parked) {
        parked = false;
        sched_ready(worker);
    }
}

/* Parks until a save waits, which it returns, or a V2 borrower's return, or until nothing needs
 * the task: NULL for both of those. */
static GraphicsHold *next_save(Task *self)
{
    GraphicsHold *h;

    for (;;) {
        if (lend_return_pending()) {
            return NULL;
        }
        h = hold_pending();
        if (h != NULL || !lend_active()) {
            return h;
        }
        parked = true;
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
}

static void hold_worker(void)
{
    Task *self = sched_current();
    GraphicsHold *h;

    for (;;) {
        kernel_lock();
        h = next_save(self);
        if (h == NULL && lend_return_pending()) {
            kernel_unlock();
            lend_return_finish();
            continue;
        }
        if (h == NULL) {
            worker = NULL;
            task_end(self, 0); /* does not return */
        }
        kernel_unlock();
        hold_save(h);
    }
}

/* Makes HOLD unless it runs already: 0, or -7 when no task slot is free. */
int32_t hold_worker_start(void)
{
    Task *task;
    int32_t id;

    if (worker != NULL) {
        return 0;
    }
    id = task_prepare(&hold_worker, (uint32_t)&hold_worker, "HOLD", TASK_SYSTEM, 0, NULL, &task);
    if (id < 0) {
        return KERR_TOO_MANY;
    }
    worker = task;
    task_start(task);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
