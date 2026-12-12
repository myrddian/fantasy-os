/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_lend.h"

#include "gfx_device.h"
#include "seq_internal.h"
#include "vcon.h"

#include <string.h>

/* The hold key and the holds (spec/abi/kernel-v6.md#the-hold-key, ADR 0028 §3 and A1).
 * Ctrl+Alt+F12 while a borrower has the screen readies the save task, HOLD, at system priority,
 * since the input interrupt cannot copy 2.4 MiB. The task waits until no task of the hold is in
 * a file call, holds them (task_hold.c), ends their graphics and sound sequencer jobs, silences
 * sound, keeps the register words and cancels the Blitter queue, waits for the Blitter and any
 * draining job, copies the save list into pool runs (graphics_save.c) and gives the lender the
 * screen with a held event. GraphicsResume (graphics_resume.c) copies it all back in the caller's
 * time and lends the screen again. Which tasks a hold holds is in graphics_group.c. */

GraphicsHold graphics_holds[HOLD_CAPACITY];

GraphicsHold *hold_of(const Task *borrower)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state != HOLD_FREE && graphics_holds[i].borrower == borrower) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

bool hold_restoring(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_RESTORING) {
            return true;
        }
    }
    return false;
}

/* The hold the save task is to make next, or NULL. */
GraphicsHold *hold_pending(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_SAVING) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

/* Whether any borrower is held or being saved or restored, which keeps the save task: a held
 * borrower may be resumed and held again after its lender has stopped lending. */
bool hold_live(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state != HOLD_FREE) {
            return true;
        }
    }
    return false;
}

/* Puts every task h still holds back where it was, and frees h and its runs, under the lock
 * throughout: for a task's end, which opens a window (kernel_window) after the tasks go back and
 * after each run's free. Called with the lock held. */
void hold_drop(GraphicsHold *h)
{
    group_release(h);
    kernel_window();
    save_free_runs_windowed(h);
    memset(h, 0, sizeof *h);
    hold_worker_wake(); /* so it ends if this was the last thing that needed it */
}

/* Lets go of a hold that is HOLD_ENDING, which only the task that made it so touches from then
 * on: its tasks go back where they were and its runs back to the pool, a step at a time, so no
 * step keeps interrupts off for long. Called without the lock. */
void hold_end(GraphicsHold *h)
{
    group_release_in_steps(h);
    save_free_runs_in_steps(h);
    kernel_lock();
    memset(h, 0, sizeof *h);
    hold_worker_wake();
    sched_preempt(); /* a task let go may outrank the caller */
    kernel_unlock();
}

/* The save task's start: it holds the hold's tasks (graphics_group.c), keeps the register words
 * and cancels the Blitter queue. A V2 machine keeps no V1 register words, which peripherals v14
 * retires. False, with h ending, when the borrower or the lender ended first: an abandoned
 * borrower's end returned the screen, and a borrower whose lender ended keeps it. Called without
 * the lock. */
static bool hold_begin(GraphicsHold *h)
{
    bool held = group_hold(h);

    kernel_lock();
    if (!held || h->abandoned || h->lender == NULL) {
        h->state = HOLD_ENDING;
        kernel_unlock();
        return false;
    }
    scene_lease_drop(h->borrower); /* the save copies the scene its lessee would write */
    if (!gfx_device_v2) {
        save_capture_registers(h);
    } else {
        graphics_capture(&h->display); /* kernel v9 §The hold, step 3 */
    }
    vcon_seq_cancel();
    gfx_device_release();
    h->begun = true;
    kernel_unlock();
    return true;
}

/* The save task's end, with fits false when the pool had no room. The lender gets the screen and
 * a held event, and the hold stays: true. Or the hold ends: a borrower that ended meanwhile has
 * returned the screen, and one the hold cannot keep, because its save did not fit or lost words
 * (no_space) or because its lender ended, is ended here, and its end returns the screen. */
static bool hold_finish(GraphicsHold *h, bool fits)
{
    bool kept = false;

    kernel_lock();
    if (h->abandoned) {
        h->state = HOLD_ENDING;
        if (gfx_device_v2 && h->begun) {
            lend_hold_abandoned(h->borrower->entry->id); /* its end left the screen to HOLD */
        }
    } else if (!fits || h->refused != 0 || h->lender == NULL) {
        h->no_space = !fits || h->refused != 0;
        h->state = HOLD_ENDING;
        if (gfx_device_v2 && fits && h->lender != NULL) {
            lend_return(h->borrower, LEND_HELD | LEND_NO_SPACE); /* a refused bind frame, E7 */
        }
        TaskKill((int32_t)h->borrower->entry->id);
    } else {
        h->worker = NULL;
        h->state = HOLD_HELD;
        lend_return(h->borrower, LEND_HELD);
        kept = true;
    }
    kernel_unlock();
    return kept;
}

/* A hold on a V2 machine (kernel v9 §The hold): no save. A borrower that has not declared
 * GraphicsRestores(1) is ended, as a save that does not fit is, and its lender gets 0901xx03
 * (owner decision D3). Otherwise a quiet device, the working set zero, the lender's registers and
 * the borrower's start, the bind frame for the lender's RASTER, and hold_finish's step 9. */
static void hold_v2(GraphicsHold *h)
{
    gfx_device_wait_drained();
    kernel_bind_step(4);
    kernel_lock();
    bool keep = graphics_restores(h->borrower) || h->abandoned; /* a dead one's flag is gone */
    if (!keep) {
        h->begun = false; /* its end, even before hold_finish's kill, is a plain return */
        h->no_space = true;
    }
    kernel_unlock();
    kernel_bind_step(3);
    if (keep) {
        gfx_device_settle_on();
        gfx_device_zero_set();
        kernel_lock();
        lend_restore_lender();
        uint32_t raster = lend_lent_raster();
        kernel_unlock();
        if (!kernel_bind_frame(raster)) {
            h->refused = 1;
        }
    }
    if (!hold_finish(h, keep)) {
        hold_end(h);
    }
}

/* One hold, made by the save task without the lock. The save list is V1's. */
void hold_save(GraphicsHold *h)
{
    bool fits;

    if (!hold_begin(h)) {
        hold_end(h); /* nothing was written, and its tasks run on */
        return;
    }
    if (gfx_device_v2) {
        hold_v2(h);
        return;
    }
    save_settle();
    fits = save_take_runs(h);
    if (fits && save_memories(h, false)) {
        save_pages(h);
    }
    if (!hold_finish(h, fits)) {
        hold_end(h);
    }
}

static GraphicsHold *free_hold(void)
{
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        if (graphics_holds[i].state == HOLD_FREE) {
            return &graphics_holds[i];
        }
    }
    return NULL;
}

/* Ctrl+Alt+F12 from the input routing: false, so the key goes on as any other, when no borrower
 * has the screen. Otherwise the key is taken, and a hold starts unless the borrow is still under
 * way, one already saves this borrower, its lender has ended or four borrowers are held. It only
 * readies the save task, which GraphicsLend made, so the interrupt does no more than that. */
bool graphics_hold_key(void)
{
    Task *b = lend_borrower();
    Task *w = hold_worker_task();
    GraphicsHold *h;

    if (b == NULL) {
        return false;
    }
    if (lend_settling()) {
        return true; /* the borrow has not finished: nothing to hold yet */
    }
    h = free_hold();
    if (hold_of(b) != NULL || lend_lender() == NULL || h == NULL || w == NULL) {
        return true;
    }
    h->state = HOLD_SAVING; /* a free hold is all zero: its end cleared it */
    h->borrower = b;
    h->lender = lend_lender();
    h->worker = w;
    hold_worker_wake(); /* the interrupt's end, or the next tick, switches to it */
    return true;
}

/* An ending task's holds: a held borrower's save is freed and the rest of its program runs on,
 * or, while a copy runs or the hold ends, the task at work on it lets it go. A lender's end ends
 * the borrowers it holds, which nobody could resume; a save in progress finds the lender gone;
 * and a hold the lender's own GraphicsResume was ending is let go here in its place. A trapped
 * HOLD's holds, to be saved or being saved or ended, are dropped: their tasks run on, and the
 * borrower keeps the screen, so no hold is left that nobody serves. */
void hold_task_end(Task *task)
{
    task->hold = NULL; /* so no drop below puts the ending task back on a queue */
    hold_worker_end(task);
    for (uint32_t i = 0; i < HOLD_CAPACITY; i++) {
        GraphicsHold *h = &graphics_holds[i];

        if (h->state != HOLD_FREE && h->worker == task) {
            h->worker = NULL;
            hold_drop(h);
            continue;
        }
        if (h->sound == task) {
            h->sound = NULL; /* a held thread that ended gets no sound claim back */
        }
        if (h->state != HOLD_FREE && h->lender == task) {
            h->lender = NULL;
            if ((h->state == HOLD_ENDING && h->worker == NULL) ||
                (h->state == HOLD_RESTORING && h->abandoned)) {
                hold_drop(h); /* the lender's GraphicsResume was at work on it and stops here */
                continue;
            }
            if (h->state == HOLD_HELD || h->state == HOLD_RESTORING) {
                h->state = HOLD_HELD;
                task_release(h->borrower, KERR_NOT_FOUND);
            }
        }
        if (h->state != HOLD_FREE && h->borrower == task) {
            if (h->state == HOLD_HELD) {
                hold_drop(h);
            } else {
                h->abandoned = true;
            }
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
