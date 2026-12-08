/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "../graphics_lend.h"
#include "../vcon.h"

/* Lending the screen (spec/abi/kernel-v6.md#lending-the-screen): without GraphicsLend another
 * task's GraphicsAcquire gets -6; with it the task borrows, starts with a plain display, has its
 * console shown, and the lender hears of it and of the borrower's end. A lender that ends while
 * lent leaves the borrower the owner until it ends, and then nobody owns. graphics_hold_test.c
 * tests the hold key and GraphicsResume. */

#define LENDER_KEY 77u
#define LOOP_FILL 0xF0261000u /* a descriptor in scratch whose next entry is itself */

static volatile int32_t borrowed;   /* the borrower's GraphicsAcquire result, plus one */
static volatile int32_t go;         /* the borrower may end */
static volatile int32_t start_ok;   /* the borrower found the plain display of ADR 0028 A3 */
static volatile int32_t lend_twice; /* the borrower's own GraphicsLend */
static volatile int32_t theme;      /* the borrower's PaletteSet of a theme entry */
static volatile int32_t borrower_id;

static void reset(void)
{
    borrowed = 0;
    go = 0;
    start_ok = 0;
    lend_twice = 0;
    theme = 0;
}

/* A queue of one 64 x 4 scratch fill that loops on itself until it is cancelled. */
static void start_looping_queue(void)
{
    volatile uint32_t *d = (volatile uint32_t *)LOOP_FILL;

    d[0] = 0;
    d[1] = (uint32_t)CONS32_BLIT_SCRATCH;
    d[2] = 0;
    d[3] = 0;
    d[4] = 0;
    d[5] = 64;
    d[6] = CONS32_PACK_XY(64, 4);
    d[7] = 9;
    d[8] = 0;
    d[9] = 0;
    d[10] = CONS32_BLIT_FILL;
    d[11] = LOOP_FILL;
    *CONS32_BLIT_QUEUE = LOOP_FILL;
}

static void take_screen(void)
{
    *CONS32_MODE = 0;
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_KEY = LENDER_KEY;
}

static void borrower(void)
{
    int32_t acquired = GraphicsAcquire();

    if (acquired != 0) {
        borrowed = acquired + 1;
        TaskExit(0);
    }
    start_ok = *CONS32_REGION(0, 1) == CONS32_PACK_XY(1024, 768) && *CONS32_REGION(1, 1) == 0 &&
               *CONS32_GLYPH_CONTROL == 0 && *CONS32_BLIT_MODE == 0 &&
               *CONS32_BLIT_QUEUE_CONTROL == 0 && (*CONS32_BLIT_QUEUE_STATUS & 1u) == 0 &&
               (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0;
    lend_twice = GraphicsLend(1);
    theme = PaletteSet(3, 0x102030u);
    *CONS32_PRESENT_KEY = 5;
    borrowed = 1;
    lend_fx_wait(&go, 3000);
    TaskExit(0);
}

static volatile int32_t unlent, lend_bad, lend_ok, shown, lent_event, lender_theme, returned,
    owner_back, key_back;

/* The lender: refused without GraphicsLend, then lent, then the borrower's end. */
static void lender(void)
{
    int32_t console = lend_fx_own_console();
    int32_t child;

    GraphicsAcquire();
    take_screen();
    child = lend_fx_spawn_on_console(&borrower, "borrower", TASK_BACKGROUND);
    lend_fx_wait(&borrowed, 2000);
    unlent = borrowed - 1;
    go = 1;
    TaskWait(child);
    reset();
    *CONS32_REGION(1, 1) = CONS32_PACK_XY(8, 8);
    *CONS32_GLYPH_CONTROL = 1;
    *CONS32_BLIT_MODE = 1;
    start_looping_queue();
    *CONS32_BLIT_QUEUE_CONTROL = 1;
    lend_bad = GraphicsLend(2);
    lend_ok = GraphicsLend(1);
    child = lend_fx_spawn_on_console(&borrower, "borrower", TASK_BACKGROUND);
    borrower_id = child;
    lend_fx_wait(&borrowed, 2000);
    shown = vcon_shown() == task_get((uint32_t)child)->vcon->id && vcon_shown() != console;
    lent_event = lend_fx_event(1000) == LEND_EVENT(LEND_LENT, child);
    lender_theme = PaletteSet(3, 0x405060u);
    go = 1;
    TaskWait(child);
    returned = lend_fx_event(1000) == LEND_EVENT(LEND_RETURNED, child);
    owner_back = graphics_owner() == sched_current() && vcon_shown() == console;
    key_back = *CONS32_PRESENT_KEY == LENDER_KEY && *CONS32_VIDEO_RASTER == 1;
    TaskExit(0);
}

bool test_lend_borrow(void)
{
    int32_t id;

    reset();
    lend_fx_console_display();
    id = TaskSpawnFn(&lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return unlent == KERR_BUSY && lend_bad == KERR_INVALID && lend_ok == 0 && borrowed == 1 &&
           start_ok && shown && lent_event && lend_twice == KERR_NOT_FOUND && theme == 0 &&
           lender_theme == KERR_NOT_FOUND && returned && owner_back && key_back &&
           graphics_owner() == NULL && *CONS32_MODE == 1 && *CONS32_VIDEO_RASTER == 0;
}

static volatile int32_t lender_up;

/* Lends, waits for the borrow and ends at once. */
static void short_lender(void)
{
    lend_fx_own_console();
    GraphicsAcquire();
    take_screen();
    GraphicsLend(1);
    borrower_id = lend_fx_spawn_on_console(&borrower, "borrower", TASK_BACKGROUND);
    lend_fx_wait(&borrowed, 2000);
    lender_up = 1;
    TaskExit(0);
}

/* Review Focus 3: the borrower keeps the screen after its lender ends, and then nobody owns it,
 * with the console's display back. */
bool test_lend_lender_ends(void)
{
    int32_t id;
    bool kept;

    reset();
    lender_up = 0;
    lend_fx_console_display();
    id = TaskSpawnFn(&short_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0 || !lender_up) {
        return false;
    }
    kept = borrowed == 1 && graphics_owner() == task_get((uint32_t)borrower_id);
    go = 1;
    TaskWait(borrower_id);
    lend_fx_tidy();
    return kept && graphics_owner() == NULL && *CONS32_MODE == 1 && *CONS32_VIDEO_RASTER == 0;
}

static volatile int32_t settled_hold, settle_events, settle_returned;

/* A full-page fill of the 1024 x 768 draw page, about 50 ms, so a borrow waits in BlitWait. */
static void start_long_fill(void)
{
    *CONS32_RASTER_BUFFER_CONTROL = CONS32_BUFFER_1024;
    for (uint32_t frames = 0; frames < 10 && !(*CONS32_RASTER_BUFFER_STATUS & 2u); frames++) {
        WaitFrame();
    }
    lend_fx_long_fill();
}

/* Review fix round 1, Important 2: the hold key during a borrow that still waits for the Blitter
 * holds nothing, so the lender hears lent once and never held. */
static void settling_lender(void)
{
    KTaskInfo info;
    int32_t child;
    bool waiting = false;

    lend_fx_own_console();
    GraphicsAcquire();
    take_screen();
    GraphicsLend(1);
    start_long_fill();
    child = lend_fx_spawn_on_console(&borrower, "borrower", TASK_BACKGROUND);
    for (uint32_t polls = 0; polls < 5 && !waiting; polls++) {
        TaskSleep(10);
        waiting = lend_settling() && (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0;
    }
    if (waiting) {
        lend_fx_hold_key();
    }
    settle_events = lend_fx_event(500) == LEND_EVENT(LEND_LENT, child) && lend_fx_event(300) == 0;
    settled_hold = waiting && borrowed == 1 && hold_of(task_get((uint32_t)child)) == NULL &&
                   TaskInfo(child, &info) == 0 && info.state != TASK_HELD;
    go = 1;
    if (hold_of(task_get((uint32_t)child)) != NULL) {
        TaskKill(child); /* a hold the gate should have refused: no wait for a held task */
    }
    TaskWait(child);
    settle_returned = lend_fx_event(1000) == LEND_EVENT(LEND_RETURNED, child);
    TaskExit(0);
}

bool test_lend_settling(void)
{
    int32_t id;

    reset();
    lend_fx_console_display();
    id = TaskSpawnFn(&settling_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return settled_hold && settle_events && settle_returned && graphics_owner() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
