/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "seq_internal.h"

/* The tasks of a hold (spec/abi/kernel-v6.md#the-hold-key): the borrower and the other threads of
 * its program, or the borrower alone when it is a thread of the lender's own program. The save
 * task holds them a few task-table entries at a time, each step under the lock on its own, so no
 * step keeps interrupts off for the whole table. Tasks not yet held may run between steps, and
 * what they can do there is covered: one that enters a file call is waited for, since a held task
 * must never keep the file system lock, and one that starts a thread, which may land in an entry
 * already passed, makes the walk run again, until a whole walk saw no task made. A walk that saw
 * none has held every task of the group that was alive when it ended. */

#define GROUP_STEP 4u /* task-table entries a step looks at: at most four tasks to hold */

enum { STEP_DONE, STEP_GONE, STEP_FILE_CALL };

/* Whether t belongs to hold h and is not held yet. */
static bool joins(const GraphicsHold *h, const Task *t)
{
    const Task *b = h->borrower;

    if (t->hold != NULL || t == h->worker) {
        return false;
    }
    return t == b ||
           (t->owner == b->owner && b->owner != h->lender->owner && t->entry->state != TASK_FREE);
}

/* Holds t, ends its graphics and sound sequencer jobs and silences its sound. */
static void hold_one(GraphicsHold *h, Task *t)
{
    task_hold(t, h);
    seq_task_hold(t, SEQ_AUTH_GRAPHICS | SEQ_AUTH_SOUND);
    if (sound_hold(t)) {
        h->sound = t;
    }
}

/* One step: holds the tasks of h among the GROUP_STEP entries at from. STEP_GONE when the
 * borrower or the lender has ended, and STEP_FILE_CALL, to be tried again, when one of them is
 * inside a file call. Called with the lock held. */
static uint32_t step(GraphicsHold *h, uint32_t from)
{
    const Task *filing = fs_call_task();

    if (h->abandoned || h->lender == NULL) {
        return STEP_GONE;
    }
    for (uint32_t i = from; i < from + GROUP_STEP; i++) {
        Task *t = task_get(i);

        if (joins(h, t)) {
            if (t == filing) {
                return STEP_FILE_CALL;
            }
            hold_one(h, t);
        }
    }
    return STEP_DONE;
}

/* One walk of the entries from first up to last. *made is the count of tasks made when the walk
 * began, and comes back, read under the last step's lock, as the count when it ended. */
static uint32_t walk(GraphicsHold *h, uint32_t first, uint32_t last, uint32_t *made)
{
    uint32_t from = first;

    while (from < last) {
        uint32_t result;

        kernel_lock();
        result = step(h, from);
        if (from + GROUP_STEP >= last) {
            *made = task_made;
        }
        kernel_unlock();
        if (result == STEP_GONE) {
            return STEP_GONE;
        }
        if (result == STEP_FILE_CALL) {
            TaskSleep(MS_PER_TICK); /* the file call goes on; the step is tried again */
        } else {
            from += GROUP_STEP;
        }
    }
    return STEP_DONE;
}

/* Holds every task of h. False when the borrower or the lender ended first, with the tasks held
 * so far still held, for the caller's drop. Called without the lock, by the save task. */
bool group_hold(GraphicsHold *h)
{
    uint32_t first = 0;
    uint32_t last = TASK_CAPACITY;
    uint32_t before;
    uint32_t after;

    kernel_lock();
    after = task_made;
    if (!h->abandoned && h->lender != NULL && h->borrower->owner == h->lender->owner) {
        first = h->borrower->entry->id / GROUP_STEP * GROUP_STEP; /* the borrower alone */
        last = first + GROUP_STEP;
    }
    kernel_unlock();
    do {
        before = after;
        if (walk(h, first, last, &after) == STEP_GONE) {
            return false;
        }
    } while (after != before);
    return true;
}

/* Puts every task h holds back where it was, with a window (kernel_window) after every 16
 * entries: a task let go is ready, sleeping or blocked again, as any other. Called with the lock
 * held, for a task's end. */
void group_release(GraphicsHold *h)
{
    Task *t = task_get(0); /* the control blocks are one array, walked without a call each */

    for (uint32_t i = 0; i < TASK_CAPACITY; i++, t++) {
        if (t->hold == h) {
            task_unhold(t);
        }
        if (i % 16u == 15u) {
            kernel_window();
        }
    }
}

/* The same a step at a time, each under the lock on its own, for a hold that is ending. Called
 * without the lock. */
void group_release_in_steps(GraphicsHold *h)
{
    for (uint32_t from = 0; from < TASK_CAPACITY; from += GROUP_STEP) {
        kernel_lock();
        for (uint32_t i = from; i < from + GROUP_STEP; i++) {
            Task *t = task_get(i);

            if (t->hold == h) {
                task_unhold(t);
            }
        }
        kernel_unlock();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
