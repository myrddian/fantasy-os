/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "gfx2_fixture.h"

#include "../gfx_device.h"
#include "../graphics_lend.h"

/* The epoch, GraphicsOwned and GraphicsRestores (spec/abi/kernel-v9.md §The epoch, §Exports) on
 * both machines, and on a V2 machine the borrow and the return of §Borrowing and §A borrower's
 * return: a lender lends, a borrower borrows and exits. The bind frame of a return is Task 13's. */

#define SUBTYPE(event) ((event) & 0xFFu)
#define BANK_MARK 0x5Au
#define EVENT_MS 3000u
#define SCANCODE_F1 58u
#define SCANCODE_F12 69u

static volatile int32_t lender_ready, lender_lent, borrower_ready, borrower_go, lessee, lease_now;
static volatile int32_t borrower_leased, lender_back, lender_go;
static volatile uint32_t lender_checks, borrower_checks, woke_epoch, lend_epoch;

static void mark_banks(void)
{
    CONS32_GFX2_SLOT(1)[0] = BANK_MARK;
    CONS32_GFX2_LIST[1023] = BANK_MARK;
}

static bool banks_zero(void)
{
    return CONS32_GFX2_SLOT(1)[0] == 0 && CONS32_GFX2_LIST[1023] == 0;
}

/* Each check that fails sets its bit in *checks. */
static void check(volatile uint32_t *checks, uint32_t bit, bool ok)
{
    if (!ok) {
        *checks |= 1u << bit;
    }
}

/* The lender: claims, declares restores, lends; on V2 marks the banks, sets ONCE with STOP, so
 * no frame runs, and sleeps in GraphicsWait, which only the borrow's epoch rise can end. */
static void lender(void)
{
    check(&lender_checks, 0, GraphicsAcquire() == 0 && GraphicsOwned() == 1);
    check(&lender_checks, 1, GraphicsRestores(2) == KERR_INVALID && GraphicsRestores(1) == 0);
    ProgramLock();
    check(&lender_checks, 2, GraphicsOwned() == 1);
    ProgramUnlock();
    check(&lender_checks, 3, GraphicsLend(1) == 0);
    lend_epoch = GraphicsEpoch();
    check(&lender_checks, 8, SceneLease(lessee) == 0 && GraphicsEpoch() == lend_epoch);
    if (gfx_device_v2) {
        mark_banks();
        *CONS32_GFX2_CONTROL = CONS32_GFX2_STOP | CONS32_GFX2_ONCE; /* no frame starts */
    }
    lender_ready = 1;
    GraphicsWait(gfx_device_v2 ? *CONS32_GFX2_FRAME_PUBLISHED : 0);
    woke_epoch = GraphicsEpoch();
    check(&lender_checks, 4, SUBTYPE(lend_fx_event(EVENT_MS)) == LEND_LENT);
    check(&lender_checks, 5, GraphicsOwned() == 0);
    lender_lent = 1;
    check(&lender_checks, 6, SUBTYPE(lend_fx_event(EVENT_MS)) == LEND_RETURNED);
    check(&lender_checks, 7, GraphicsOwned() == 1 && (!gfx_device_v2 || banks_zero()));
    lender_back = 1;
    lend_fx_wait(&lender_go, EVENT_MS);
    TaskExit(0);
}

/* The borrower finds the banks zero and the device stopped on V2, marks the banks, leases the
 * scene to the test's task and waits to be told to exit. */
static void borrower(void)
{
    check(&borrower_checks, 0, GraphicsRestores(1) == KERR_NOT_FOUND);
    check(&borrower_checks, 1, GraphicsAcquire() == 0 && GraphicsOwned() == 1);
    if (gfx_device_v2) {
        check(&borrower_checks, 2,
              banks_zero() && *CONS32_GFX2_CONTROL == CONS32_GFX2_STOP); /* ONCE released */
        mark_banks();
    }
    borrower_ready = 1;
    lend_fx_wait(&lease_now, EVENT_MS);
    uint32_t epoch = GraphicsEpoch();
    check(&borrower_checks, 3, SceneLease(lessee) == 0 && GraphicsEpoch() == epoch);
    borrower_leased = 1;
    lend_fx_wait(&borrower_go, EVENT_MS);
    TaskExit(5);
}

static void reset(void)
{
    lender_ready = lender_lent = borrower_ready = borrower_go = lease_now = borrower_leased = 0;
    lender_back = lender_go = 0;
    lessee = TaskId();
    lender_checks = borrower_checks = woke_epoch = lend_epoch = 0;
}

/* Every event the cycle passes: a first claim, a borrow, a borrower's end with its lender alive
 * and an owner's end with no lender each add 1; a lease and its return add 0, and the borrow
 * ends the lender's lease. On V2 the lender asleep in GraphicsWait wakes at the borrow and finds
 * the epoch risen. */
bool test_graphics_epoch_lend(void)
{
    reset();
    lend_fx_console_display();
    uint32_t start = GraphicsEpoch();
    bool unowned = GraphicsOwned() == 0;
    int32_t console = ConCreate(0, 0);
    ConChildren(console);
    int32_t a = TaskSpawnFn(&lender, "lender", TASK_INTERACTIVE, 1);
    ConChildren(0);
    bool ready = a > 0 && lend_fx_wait(&lender_ready, EVENT_MS) && SceneLessee() == lessee;
    uint32_t claimed = GraphicsEpoch();
    lend_fx_console_key(SCANCODE_F1); /* a console switch and back changes no owner */
    TaskSleep(5u * MS_PER_TICK);
    lend_fx_console_key(SCANCODE_F12);
    TaskSleep(5u * MS_PER_TICK);
    bool switched = GraphicsEpoch() == claimed && graphics_owner() == task_get((uint32_t)a);
    int32_t b = TaskSpawnFn(&borrower, "borrower", TASK_INTERACTIVE, 1);
    bool borrowed = b > 0 && lend_fx_wait(&borrower_ready, EVENT_MS) &&
                    lend_fx_wait(&lender_lent, EVENT_MS);
    uint32_t lent = GraphicsEpoch();
    bool across = SceneLessee() == 0; /* the borrow ended the lender's lease to this task */
    lease_now = 1;
    bool leased = lend_fx_wait(&borrower_leased, EVENT_MS) && SceneLessee() == lessee &&
                  SceneReturn() == 0 && GraphicsEpoch() == lent;
    borrower_go = 1;
    /* On V2 the return ends in HOLD, which raises the epoch once the lender's frame is bound. */
    bool returned = TaskWait(b) == 5 && lend_fx_wait(&lender_back, EVENT_MS) &&
                    GraphicsEpoch() == lent + 1u;
    lender_go = 1;
    bool ended = TaskWait(a) == 0 && GraphicsEpoch() == lent + 2u &&
                 !graphics_restores(task_get((uint32_t)a));
    lend_fx_tidy();
    ConFree(console);
    return unowned && ready && switched && borrowed && across && leased && returned && ended &&
           claimed == start + 1u && lend_epoch == claimed && lent == claimed + 1u &&
           (!gfx_device_v2 || woke_epoch == lent) &&
           lender_checks == 0 && borrower_checks == 0;
}

static volatile int32_t frame_owner_ready;

static void frame_owner(void)
{
    if (GraphicsAcquire() != 0 || !gfx2_fill_commit(CONS32_GFX2_ONCE)) {
        TaskExit(90);
    }
    WaitFrame();
    frame_owner_ready = 1;
    for (;;) {
        TaskSleep(10);
    }
}

/* Kernel v9 §Graphics task end on V2: an owner killed while its frame of about 598,000 edges
 * runs leaves STOP set at once and the console's display shown; the frame completes and is
 * published, the device then stays stopped, and the next owner's claim is 0. */
bool test_graphics_owner_end_mid_frame(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    frame_owner_ready = 0;
    lend_fx_console_display();
    uint32_t published = *CONS32_GFX2_FRAME_PUBLISHED;
    int32_t id = TaskSpawnFn(&frame_owner, "frameown", TASK_INTERACTIVE, 1);
    bool running = id > 0 && lend_fx_wait(&frame_owner_ready, EVENT_MS) && !gfx_device_quiet();
    bool killed = TaskKill(id) == 0 && TaskWait(id) == -1;
    bool at_once = (*CONS32_GFX2_CONTROL & CONS32_GFX2_STOP) != 0 && *CONS32_MODE == 1 &&
                   *CONS32_VIDEO_RASTER == 0 && *CONS32_GFX2_FRAME_PUBLISHED == published;
    gfx_device_settle_on();
    bool published_once = *CONS32_GFX2_FRAME_PUBLISHED == published + 1u;
    WaitFrame();
    WaitFrame();
    bool stopped = gfx_device_quiet() && *CONS32_GFX2_FRAME_PUBLISHED == published + 1u;
    int32_t next = TaskSpawnFn(&lend_fx_acquire_exit, "acquirer", TASK_INTERACTIVE, 1);
    bool claimed = next > 0 && TaskWait(next) == 0;
    gfx_device_zero_set();
    return running && killed && at_once && published_once && stopped && claimed;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
