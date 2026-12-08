/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../vcon.h"

/* The hold key and GraphicsResume (spec/abi/kernel-v6.md#the-hold-key): Ctrl+Alt+F12 while a
 * borrower fills its draw page (hold_filler.c) holds it, gives the lender its display and console
 * back and queues a held event; GraphicsResume brings back every word of the save list that the
 * lender scribbled over, and the borrower runs on. A held borrower that is killed frees its save,
 * a lender's end ends the borrower it holds, and a save that does not fit ends the borrower. */

#define LENDER_KEY 77u
#define PAGE_RUN 192u /* the pool pages of one 1024 x 768 page */

static volatile int32_t held_event, held_state, frozen, lender_back, theme, bad_resume, resumed,
    lent_again, restored, pool_back, child_code, returned;

static void held_checks(int32_t child)
{
    KTaskInfo info;
    uint32_t mark;

    held_event = lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child);
    held_state = TaskInfo(child, &info) == 0 && info.state == TASK_HELD;
    mark = hold_fx_progress;
    TaskSleep(50);
    frozen = hold_fx_progress == mark;
    lender_back = *CONS32_PRESENT_KEY == LENDER_KEY && *CONS32_VIDEO_RASTER == 1 &&
                  vcon_shown() == sched_current()->vcon->id && graphics_owner() == sched_current();
    theme = PaletteSet(3, 0x405060u);
}

static void hold_lender(void)
{
    uint32_t before;
    int32_t child = hold_fx_start_filler();

    before = lend_fx_pool_used();
    lend_fx_hold_key();
    held_checks(child);
    hold_fx_scribble();
    bad_resume = GraphicsResume(TaskId());
    resumed = GraphicsResume(child);
    lent_again = lend_fx_event(500) == LEND_EVENT(LEND_LENT, child);
    restored = hold_fx_marks_hold();
    pool_back = lend_fx_pool_used() == before - hold_fx_job_pages; /* the hold ended the job */
    hold_fx_go = 1;
    child_code = TaskWait(child);
    returned = lend_fx_event(1000) == LEND_EVENT(LEND_RETURNED, child);
    TaskExit(0);
}

bool test_hold_resume(void)
{
    int32_t id;

    hold_fx_reset(true);
    lend_fx_console_display();
    id = TaskSpawnFn(&hold_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return held_event && held_state && frozen && lender_back && theme == 0 &&
           bad_resume == KERR_INVALID && resumed == 0 && lent_again && restored && pool_back &&
           hold_fx_pages_ok && child_code == 7 && returned && graphics_owner() == NULL;
}

static volatile int32_t killed, freed;

/* Review Focus 3: a held borrower killed by the lender frees its save. */
static void kill_lender(void)
{
    uint32_t before;
    int32_t child = hold_fx_start_filler();

    before = lend_fx_pool_used();
    lend_fx_hold_key();
    held_event = lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child);
    killed = lend_fx_pool_used() > before && TaskKill(child) == 0 && TaskWait(child) == -1;
    freed = lend_fx_pool_used() == before - 1u - hold_fx_job_pages &&
            GraphicsResume(child) == KERR_INVALID && graphics_owner() == sched_current();
    TaskExit(0);
}

bool test_hold_kill(void)
{
    int32_t id;

    hold_fx_reset(false);
    lend_fx_console_display();
    id = TaskSpawnFn(&kill_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return held_event && killed && freed && graphics_owner() == NULL;
}

static volatile int32_t held_child;

/* A lender that ends while its borrower is held ends the borrower too. */
static void leaving_lender(void)
{
    int32_t child = hold_fx_start_filler();

    held_child = child;
    lend_fx_hold_key();
    held_event = lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child);
    TaskExit(0);
}

bool test_hold_lender_ends(void)
{
    uint32_t before = lend_fx_pool_used();
    int32_t id;

    hold_fx_reset(false);
    lend_fx_console_display();
    id = TaskSpawnFn(&leaving_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return held_event && TaskWait(held_child) == -1 && lend_fx_pool_used() == before &&
           graphics_owner() == NULL && *CONS32_MODE == 1;
}

static uint32_t taken[64];
static uint32_t taken_pages[64];

/* Takes every free run of a page's size or more, so no page of the save fits. */
static uint32_t take_pool(void)
{
    uint32_t n = 0;

    kernel_lock();
    while (n < 64 && pool_largest_run() >= PAGE_RUN) {
        taken_pages[n] = pool_largest_run();
        taken[n] = PagesAlloc(taken_pages[n]);
        n++;
    }
    kernel_unlock();
    return n;
}

static void give_pool(uint32_t n)
{
    kernel_lock();
    for (uint32_t i = 0; i < n; i++) {
        PagesFree(taken[i], taken_pages[i]);
    }
    kernel_unlock();
}

static volatile int32_t no_space_event, ended, owner_again;

/* Review Focus 4: with the pool too small for the save, the hold key ends the borrower. */
static void full_lender(void)
{
    int32_t child = hold_fx_start_filler();
    uint32_t runs = take_pool();
    uint32_t before = lend_fx_pool_used();

    lend_fx_hold_key();
    no_space_event = lend_fx_event(3000) == (LEND_EVENT(LEND_RETURNED, child) | LEND_NO_SPACE);
    /* The borrower's own heap page goes back with it, and nothing of the save stays. */
    ended = TaskWait(child) == -1 && lend_fx_pool_used() == before - 1u - hold_fx_job_pages;
    owner_again = graphics_owner() == sched_current() && PaletteSet(3, 0x405060u) == 0;
    give_pool(runs);
    TaskExit(0);
}

bool test_hold_no_space(void)
{
    int32_t id;

    hold_fx_reset(false);
    lend_fx_console_display();
    id = TaskSpawnFn(&full_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return no_space_event && ended && owner_again && graphics_owner() == NULL;
}

static volatile int32_t sound_ready, first_wait, second_wait;

/* A borrower whose audio thread is the borrower itself: it waits on a channel that never ends. */
static void sound_borrower(void)
{
    if (GraphicsAcquire() != 0 || SoundAcquire() != 0) {
        TaskExit(90);
    }
    *CONS32_CHANNEL_CONTROL(7) = CONS32_CHANNEL_IRQ;
    sound_ready = 1;
    first_wait = SoundWait(128u);
    *CONS32_CHANNEL_START(7) = 0;
    *CONS32_CHANNEL_LENGTH(7) = 8;
    *CONS32_CHANNEL_LOOP_LENGTH(7) = 0;
    *CONS32_CHANNEL_RATE(7) = 0x10000u;
    *CONS32_CHANNEL_CONTROL(7) = CONS32_CHANNEL_IRQ | CONS32_CHANNEL_PLAY;
    second_wait = SoundWait(128u);
    TaskExit(7);
}

static volatile int32_t sound_blocked, sound_held, sound_kept, sound_back, sound_code;

static void sound_lender(void)
{
    int32_t child = hold_fx_start(&sound_borrower, &sound_ready);

    for (uint32_t polls = 0; polls < 100 && kernel_task_table[child].state != TASK_BLOCKED;
         polls++) {
        TaskSleep(10);
    }
    sound_blocked = kernel_task_table[child].state == TASK_BLOCKED;
    lend_fx_hold_key();
    sound_held = lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child);
    TaskSleep(30);
    sound_kept = first_wait == 0; /* the wake waits for the resume */
    sound_back = GraphicsResume(child) == 0 && lend_fx_event(500) == LEND_EVENT(LEND_LENT, child);
    for (uint32_t polls = 0; polls < 100 && second_wait == 0; polls++) {
        TaskSleep(10);
    }
    if (second_wait == 0) {
        TaskKill(child); /* a lost wake fails the test rather than hanging it */
    }
    sound_code = TaskWait(child);
    TaskExit(0);
}

/* Final review I1: a borrower blocked in SoundWait when the hold key holds it gets -6 once
 * resumed, and a new SoundWait after GraphicsResume, with the claim given back, waits as before. */
bool test_hold_sound_wait(void)
{
    int32_t id;

    sound_ready = 0;
    first_wait = 0;
    second_wait = 0;
    lend_fx_console_display();
    id = TaskSpawnFn(&sound_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return sound_blocked && sound_held && sound_kept && sound_back && sound_code == 7 &&
           first_wait == KERR_BUSY && second_wait == 128 && graphics_owner() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
