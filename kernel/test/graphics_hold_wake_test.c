/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../timing.h"

/* The save task's waits (review fix round 2). While HOLD saves a buffered borrower it blocks for
 * the Blitter and for frames, on wait lists that use the ready-queue link, and a borrower's end
 * calls for HOLD's attention just then. The borrower is killed while HOLD sits on a list, the
 * Blitter's in one test and, once its flip is pending, the frame's in the other; other tasks wait
 * on both lists throughout. Afterwards the lists must be whole, every waiter still woken, the
 * screen the lender's, the pool back and HOLD parked. A hold the striker missed is resumed and
 * made again (hold_until_struck). */

#define PACERS 2u
#define HOLD_TRIES 4u /* holds until the striker finds its moment */

static volatile int32_t child_id, want, struck, quit, stop, started, ok_a, ok_b, ok_c, ok_d;
static volatile uint32_t beats[PACERS];

/* A waiter on both lists, as a program's frame loop is. */
static void pacer(void)
{
    uint32_t me = (uint32_t)started++;

    while (!stop) {
        BlitWait();
        WaitFrame();
        beats[me]++;
    }
}

/* Whether HOLD waits on the wanted list during the save of b: for a frame, only in the flip. */
static bool strike_now(const Task *b)
{
    const GraphicsHold *h = hold_of(b);
    const Task *w = hold_worker_task();

    if (h == NULL || h->state != HOLD_SAVING || w == NULL || (int32_t)event_waiting(w) != want) {
        return false;
    }
    return want == (int32_t)EVENT_WAIT_BLIT ||
           (*CONS32_RASTER_BUFFER_STATUS & CONS32_BUFFER_PENDING(CONS32_BUFFER_1024)) != 0;
}

/* At background priority, so it runs once HOLD and every other task sleeps, and looks without a
 * sleep of its own: it ends the borrower the moment HOLD is on the wanted list. */
static void striker(void)
{
    const Task *b = task_get((uint32_t)child_id);

    while (!quit && !struck) {
        kernel_lock();
        if (strike_now(b)) {
            struck = 1;
            TaskKill(child_id);
        }
        kernel_unlock();
    }
}

/* Five frames, each really waited for, with both lists whole after each. */
static bool lists_whole(void)
{
    bool whole = true;

    for (uint32_t i = 0; i < 5 && whole; i++) {
        uint32_t frame = *CONS32_VIDEO_FRAME;

        whole = WaitFrame() != frame;
        kernel_lock();
        whole = whole && event_lists_sound();
        kernel_unlock();
    }
    return whole;
}

static bool pacers_beat(void)
{
    uint32_t before[PACERS];
    bool beat = true;

    for (uint32_t i = 0; i < PACERS; i++) {
        before[i] = beats[i];
    }
    TaskSleep(100);
    for (uint32_t i = 0; i < PACERS; i++) {
        beat = beat && beats[i] != before[i];
    }
    return beat;
}

/* Waits, for at most 500 ms, for task to end by itself, and ends it otherwise. */
static bool ended(int32_t task)
{
    for (uint32_t polls = 0; polls < 50; polls++) {
        if (kernel_task_table[task].state == TASK_FREE) {
            return true;
        }
        TaskSleep(10);
    }
    TaskKill(task);
    return false;
}

/* Holds the borrower until the striker has struck, at most HOLD_TRIES times. Whether HOLD ever
 * waits for a frame with its flip pending depends on where in a frame the flip lands, which moves
 * with the kernel's code layout: a flip asked for just before a vertical blank is published before
 * HOLD looks, and HOLD never waits. A save the striker missed ends with the borrower held, and the
 * lender resumes it and holds it again, at another point of the frame. */
static bool hold_until_struck(int32_t child)
{
    for (uint32_t tries = 0; tries < HOLD_TRIES; tries++) {
        KTaskInfo info;
        bool held = false;

        lend_fx_hold_key();
        for (uint32_t waited = 0; waited < 3000 && !struck && !held; waited += 10) {
            TaskSleep(10);
            const GraphicsHold *h = hold_of(task_get((uint32_t)child));

            held = !struck && TaskInfo(child, &info) == 0 && info.state == TASK_HELD && h != NULL &&
                   h->state == HOLD_HELD;
        }
        if (struck) {
            return true;
        }
        if (!held || lend_fx_event(500) != LEND_EVENT(LEND_HELD, child) ||
            GraphicsResume(child) != 0 || lend_fx_event(500) != LEND_EVENT(LEND_LENT, child)) {
            return false;
        }
    }
    return false;
}

static void wake_lender(void)
{
    int32_t child = hold_fx_start_filler();
    int32_t pacers[PACERS];
    int32_t hit;
    uint32_t before;

    child_id = child;
    for (uint32_t i = 0; i < PACERS; i++) {
        pacers[i] = TaskSpawnFn(&pacer, "pacer", TASK_SYSTEM, 1);
    }
    hit = TaskSpawnFn(&striker, "striker", TASK_BACKGROUND, 1);
    before = lend_fx_pool_used();
    ok_a = hold_until_struck(child) && TaskWait(child) == -1 &&
           lend_fx_event(3000) == LEND_EVENT(LEND_RETURNED, child);
    quit = 1;
    ok_b = ended(hit) && lend_fx_no_hold(child) && lend_fx_lender_display() && lists_whole();
    ok_c = pacers_beat() && event_waiting(hold_worker_task()) == 0;
    stop = 1;
    ok_d = true;
    for (uint32_t i = 0; i < PACERS; i++) {
        ok_d = ended(pacers[i]) && ok_d;
    }
    /* The heap pages of the borrower, the striker and the pacers went back, and the save's. */
    ok_d = ok_d && lend_fx_pool_used() == before - 2u - PACERS;
    TaskExit(0);
}

static bool kill_in_wait(uint32_t list, int32_t blits)
{
    bool whole;

    hold_fx_reset(false);
    hold_fx_blits = blits;
    want = (int32_t)list;
    child_id = 0;
    struck = 0;
    quit = 0;
    stop = 0;
    started = 0;
    ok_a = 0;
    ok_b = 0;
    ok_c = 0;
    ok_d = 0;
    lend_fx_run(&wake_lender);
    BlitWait(); /* the borrower's last fill may still run */
    kernel_lock();
    whole = event_lists_sound();
    kernel_unlock();
    return struck && ok_a && ok_b && ok_c && ok_d && whole && lend_fx_no_worker() &&
           graphics_owner() == NULL;
}

/* Critical 1: the borrower ends while HOLD waits for a frame in the flip of a buffered save. */
bool test_hold_kill_frame_wait(void)
{
    return kill_in_wait(EVENT_WAIT_FRAME, 0);
}

/* Critical 1: the borrower ends while HOLD waits for the Blitter before the save. */
bool test_hold_kill_blit_wait(void)
{
    return kill_in_wait(EVENT_WAIT_BLIT, 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
