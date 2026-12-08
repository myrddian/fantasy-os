/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../seq_internal.h"

/* Edges of lending (review fix round 2): the hold key still works on a borrower resumed after its
 * lender stopped lending; a hold takes every thread of the borrower's program; and a lender that
 * ends while a borrow waits for its sequencer jobs to drain takes the borrow with it. */

static volatile int32_t child_id, stop, ok_a, ok_b, ok_c, ok_d;

static void reset_flags(void)
{
    hold_fx_reset(false);
    hold_fx_direct = 1;
    child_id = 0;
    stop = 0;
    ok_a = 0;
    ok_b = 0;
    ok_c = 0;
    ok_d = 0;
}

/* Lets child end and returns its exit code; a child still held is ended, so no wait hangs. */
static int32_t finish(int32_t child)
{
    hold_fx_go = 1;
    if (hold_of(task_get((uint32_t)child)) != NULL) {
        TaskKill(child);
    }
    return TaskWait(child);
}

static bool hold_again(int32_t child)
{
    lend_fx_hold_key();
    return lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child);
}

static void lend_off_lender(void)
{
    int32_t child = hold_fx_start_filler();

    ok_a = hold_again(child) && GraphicsLend(0) == 0;
    TaskSleep(30); /* the save task has had its turn, and stays for the held borrower */
    ok_a = ok_a && hold_worker_task() != NULL && GraphicsResume(child) == 0 &&
           lend_fx_event(500) == LEND_EVENT(LEND_LENT, child);
    ok_b = hold_again(child) && GraphicsResume(child) == 0 && hold_fx_marks_hold() &&
           lend_fx_event(500) == LEND_EVENT(LEND_LENT, child);
    ok_c = finish(child) == 7 && hold_fx_pages_ok &&
           lend_fx_event(1000) == LEND_EVENT(LEND_RETURNED, child);
    ok_d = lend_fx_no_worker(); /* nothing lent, borrowed or held any more */
    TaskExit(0);
}

/* Important 2: GraphicsLend(0) with a borrower held keeps the save task, so the key holds the
 * borrower again after its resume; the task ends once the borrower has. */
bool test_hold_after_lend_off(void)
{
    reset_flags();
    lend_fx_run(&lend_off_lender);
    return ok_a && ok_b && ok_c && ok_d && graphics_owner() == NULL;
}

#define THREADS 3u

static volatile uint32_t turns[THREADS];

static void spinning(void)
{
    while (!stop) {
        turns[0]++;
    }
}

static void sleeping(void)
{
    while (!stop) {
        TaskSleep(10);
        turns[1]++;
    }
}

static void framing(void)
{
    while (!stop) {
        WaitFrame();
        turns[2]++;
    }
}

/* Starts fn as a thread of program's: the loader names the program a thread's owner, and the
 * test kernel's own tasks stand in for a loaded program's here. */
static int32_t thread_of(int32_t program, void (*fn)(void))
{
    int32_t id = TaskSpawnFn(fn, "thread", TASK_BACKGROUND, 1);

    kernel_lock();
    task_get((uint32_t)id)->owner = task_get((uint32_t)program);
    kernel_unlock();
    return id;
}

static bool all_in_state(const int32_t *ids, bool held)
{
    KTaskInfo info;

    for (uint32_t i = 0; i < THREADS + 1u; i++) {
        if (TaskInfo(ids[i], &info) != 0 || (info.state == TASK_HELD) != held) {
            return false;
        }
    }
    return true;
}

/* Whether every thread took a turn, or with moved false none did, in the next 60 ms. */
static bool turned(bool moved)
{
    uint32_t before[THREADS];

    for (uint32_t i = 0; i < THREADS; i++) {
        before[i] = turns[i];
    }
    TaskSleep(60);
    for (uint32_t i = 0; i < THREADS; i++) {
        if ((turns[i] != before[i]) != moved) {
            return false;
        }
    }
    return true;
}

static void group_lender(void)
{
    int32_t ids[THREADS + 1u];

    ids[0] = hold_fx_start_filler();
    ids[1] = thread_of(ids[0], &spinning);
    ids[2] = thread_of(ids[0], &sleeping);
    ids[3] = thread_of(ids[0], &framing);
    ok_a = turned(true) && hold_again(ids[0]) && all_in_state(ids, true) && turned(false);
    ok_b = GraphicsResume(ids[0]) == 0 && all_in_state(ids, false) && turned(true) &&
           lend_fx_event(500) == LEND_EVENT(LEND_LENT, ids[0]);
    ok_c = hold_again(ids[0]) && all_in_state(ids, true);
    TaskKill(ids[0]); /* held or not, so no wait below hangs: its end lets the others run on */
    ok_c = ok_c && TaskWait(ids[0]) == -1 && turned(true);
    stop = 1;
    ok_d = true;
    for (uint32_t i = 1; i <= THREADS; i++) {
        ok_d = TaskWait(ids[i]) == 0 && ok_d;
    }
    TaskExit(0);
}

/* Important 3: a borrower of another program is held with its program's threads, a few task-table
 * entries at a step; a resume, and the held borrower's end, let them all run again. */
bool test_hold_group(void)
{
    reset_flags();
    lend_fx_run(&group_lender);
    return ok_a && ok_b && ok_c && ok_d && lend_fx_no_worker() && graphics_owner() == NULL;
}

/* A graphics sequencer job that kicks a Blitter queue of one fill of the whole buffered draw
 * page, about 50 ms of work: a borrow ends the job and then sleeps until that fill has drained. */
#define KICK_FILL 0xF0261000u  /* the descriptor, in scratch */
#define QUEUE_KICK 0x1005C108u /* MOVE to BLIT_QUEUE, the guarded kick of peripherals v12 */

static const uint32_t kick_list[] = {QUEUE_KICK, KICK_FILL, 0, 0};
static volatile int32_t lender_id, lending, seen, first, second, owned, done;

static bool start_draining_job(void)
{
    const SeqConfig config = {kick_list, 2, NULL, 0, 0, SEQ_AUTH_GRAPHICS, KICK_FILL, 48};
    volatile uint32_t *d = (volatile uint32_t *)KICK_FILL;

    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
    for (uint32_t frames = 0; frames < 10 && !(*CONS32_RASTER_BUFFER_STATUS & 2u); frames++) {
        WaitFrame();
    }
    for (uint32_t i = 0; i < 12; i++) {
        d[i] = 0;
    }
    d[1] = (uint32_t)CONS32_HIRES_FRAMEBUFFER;
    d[6] = CONS32_PACK_XY(1024, 768);
    d[7] = 0x21;
    d[10] = CONS32_BLIT_FILL;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
    return seq_available() && SeqOpen(&config) > 0;
}

static void doomed_lender(void)
{
    lend_fx_own_console();
    GraphicsAcquire();
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    lending = start_draining_job() && GraphicsLend(1) == 0;
    lend_fx_wait(&stop, 3000); /* the reaper ends this task first */
    TaskExit(0);
}

/* At background priority, as the striker of graphics_hold_wake_test.c: it ends the lender once
 * a borrow is reserved and sleeps for the lender's job to drain. */
static void reaper(void)
{
    while (!stop && !seen) {
        kernel_lock();
        if (lend_settling() && graphics_owner() == task_get((uint32_t)lender_id)) {
            seen = 1;
            TaskKill(lender_id);
        }
        kernel_unlock();
    }
}

static void late_borrower(void)
{
    first = GraphicsAcquire();
    for (uint32_t tries = 0; tries < 20; tries++) {
        second = GraphicsAcquire(); /* -6 for as long as the fill still drains */
        if (second != KERR_BUSY) {
            break;
        }
        TaskSleep(10);
    }
    owned =
        graphics_owner() == sched_current() && !lend_borrowing(sched_current()) && !lend_settling();
    done = 1;
}

/* Minor 5: the lender ends while a reserved borrow waits. The borrow gives -6, having changed
 * nothing, and the next acquire finds a screen nobody owns. */
bool test_lend_lender_ends_reserved(void)
{
    int32_t tasks[3];

    reset_flags();
    lending = 0;
    seen = 0;
    done = 0;
    lend_fx_console_display();
    lender_id = TaskSpawnFn(&doomed_lender, "lender", TASK_INTERACTIVE, 1);
    tasks[0] = lender_id;
    lend_fx_wait(&lending, 1000);
    tasks[1] = TaskSpawnFn(&reaper, "reaper", TASK_BACKGROUND, 1);
    tasks[2] = TaskSpawnFn(&late_borrower, "borrower", TASK_INTERACTIVE, 1);
    lend_fx_wait(&done, 2000);
    stop = 1;
    for (uint32_t i = 0; i < 3; i++) {
        TaskWait(tasks[i]);
    }
    lend_fx_tidy();
    return lending && seen && first == KERR_BUSY && second == 0 && owned && lend_fx_no_worker() &&
           graphics_owner() == NULL && lend_borrower() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
