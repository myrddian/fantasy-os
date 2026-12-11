/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../timing.h"

#include "../gfx_device_internal.h"

#include <cons32_gfx2.h>

/* Interrupt source 10, FRAME_PUBLISHED, and the waits built on it (spec/abi/kernel-v9.md
 * §Interrupts, §GraphicsWait and §BlitWait). The list uses the ready-queue link, as the frame
 * list of events.c does; the interrupt handler takes sleepers off, so it is __shared. */
typedef Task *__shared TaskLink;

static TaskLink published_waiters;
static TaskLink *__shared published_tail = &published_waiters;

/* A wait may sleep only from a task other than the idle task that holds no lock level but the
 * call's own: a caller deeper in the lock, such as a program inside ProgramLock, has interrupts
 * off (as vcon_writer decides). Called with the lock held. */
static bool may_sleep(const Task *task)
{
    return task->entry->id != 0 && kernel_lock_depth() == 1u;
}

/* Design ruling V7. The compare and the sleep are one span under the lock, so a publication
 * cannot fall between them. A V1 machine has no source 10: there it is WaitFrame and returns 0. */
uint32_t GraphicsWait(uint32_t published)
{
    Task *task;
    uint32_t now;

    if (!gfx_device_v2) {
        WaitFrame();
        return 0;
    }
    kernel_lock();
    task = sched_current();
    now = *CONS32_GFX2_FRAME_PUBLISHED;
    if (now == published && may_sleep(task)) {
        task->entry->state = TASK_BLOCKED;
        task->next = NULL;
        *published_tail = task;
        published_tail = &task->next;
        Schedule();
        now = *CONS32_GFX2_FRAME_PUBLISHED;
    }
    kernel_unlock();
    return now;
}

/* Every sleeper becomes ready, in the order it slept: a held one only ready to resume
 * (sched_ready). Source 10's handler and the epoch's change (Task 12) call it with the lock. */
void graphics_waiters_wake(void)
{
    Task *task = published_waiters;

    published_waiters = NULL;
    published_tail = &published_waiters;
    while (task != NULL) {
        Task *next = task->next;

        task->next = NULL;
        sched_ready(task);
        task = next;
    }
}

/* Source 10, after the frame source's handler: ACK first, so a publication during the wake
 * raises it again; one run serves every publication since the last. */
void publish_interrupt(void)
{
    *CONS32_IRQ_ACK = CONS32_IRQ_FRAME_PUBLISHED;
    graphics_waiters_wake();
}

/* An ending task leaves the list before its slot is released. */
void graphics_wait_task_end(Task *task)
{
    TaskLink *at = &published_waiters;

    while (*at != NULL && *at != task) {
        at = &(*at)->next;
    }
    if (*at == task) {
        *at = task->next;
        if (*at == NULL) {
            published_tail = at;
        }
        task->next = NULL;
    }
}

/* Whether task sleeps in GraphicsWait, for the tests. */
bool graphics_waiting(const Task *task)
{
    const Task *at = published_waiters;

    while (at != NULL && at != task) {
        at = at->next;
    }
    return at != NULL;
}

/* BlitWait on a V2 machine (ruling K2 replaced): 0 once the device is quiet, looking again at
 * each vertical blank, and -6 when it is still not quiet at the GFX_SETTLE_FRAMES-th blank after
 * the call. Where it cannot sleep it looks once. */
int32_t blit_wait_v2(void)
{
    bool sleeps;

    kernel_lock();
    sleeps = may_sleep(sched_current());
    kernel_unlock();
    for (uint32_t frames = 0;; frames++) {
        if (gfx_v2_quiet()) {
            return 0;
        }
        if (!sleeps || frames == GFX_SETTLE_FRAMES) {
            return KERR_BUSY;
        }
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
