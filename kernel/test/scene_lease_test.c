/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "switch_fixture.h"

#include "../graphics_lend.h"

/* The scene lease (spec/abi/kernel-v6.md#the-scene-lease, ADR 0028 Amendment 1 A4): only the
 * graphics owner leases, to one task at a time; the lessee or its end returns it, and so does
 * any move or end of the owner's authority, while a text console over the owner keeps it. The
 * return writes no register, so the scene the lessee left stays presented. */

#define SCENE_SIZE_MARK CONS32_PACK_XY(160, 120)
#define ORIGIN_MARK CONS32_PACK_XY(200, 100)

static volatile int32_t lessee_go, lessee_done, lessee_saw, lessee_own, lessee_first,
    lessee_second, lessee_trap;

static void reset(void)
{
    lessee_go = 0;
    lessee_done = 0;
    lessee_saw = 0;
    lessee_own = 0;
    lessee_first = 0;
    lessee_second = 0;
}

/* A lessee: waits for go, sees its lease, may not lease on, returns it once, then waits again
 * for go to be set to 2 and ends, or traps once it has written the scene when lessee_trap is
 * set. */
static void lessee(void)
{
    lend_fx_wait(&lessee_go, 2000);
    lessee_saw = SceneLessee() == TaskId();
    lessee_own = SceneLease(TaskId());
    if (lessee_trap) {
        *CONS32_VIDEO_SCENE_SIZE = SCENE_SIZE_MARK;
        lessee_done = 1;
        lessee_first = *(const volatile int32_t *)0x01000000u;
    }
    lessee_first = SceneReturn();
    lessee_second = SceneReturn();
    lessee_done = 1;
    while (lessee_go != 2) {
        TaskSleep(10);
    }
}

static int32_t start_lessee(void)
{
    return TaskSpawnFn(&lessee, "lessee", TASK_BACKGROUND, 1);
}

static void bystander(void)
{
    for (;;) {
        TaskSleep(10);
    }
}

static volatile int32_t outsider, bad_zero, bad_self, bad_far, bad_free, leased, again, other,
    owner_return, seen, relet, ended_back;

/* The owner: the refusals, a lease and its return by the lessee, a second lease and its return
 * by the lessee's end. */
static void owner(void)
{
    int32_t child, second;

    lend_fx_own_console();
    outsider = SceneLease(1);
    GraphicsAcquire();
    switch_fx_take_display();
    child = start_lessee();
    second = TaskSpawnFn(&bystander, "bystander", TASK_BACKGROUND, 1);
    bad_zero = SceneLease(0);
    bad_self = SceneLease(TaskId());
    bad_far = SceneLease((int32_t)TASK_CAPACITY);
    bad_free = SceneLease(60);
    leased = SceneLease(child);
    again = SceneLease(child);
    other = SceneLease(second);
    seen = SceneLessee() == child;
    owner_return = SceneReturn();
    lessee_go = 1;
    lend_fx_wait(&lessee_done, 2000);
    relet = SceneLessee() == 0 && SceneLease(child) == 0;
    lessee_go = 2;
    TaskWait(child);
    ended_back = SceneLessee() == 0;
    TaskKill(second);
    TaskWait(second);
    TaskExit(0);
}

bool test_scene_lease_calls(void)
{
    reset();
    lessee_trap = 0;
    lend_fx_run(&owner);
    return outsider == KERR_NOT_FOUND && bad_zero == KERR_INVALID && bad_self == KERR_INVALID &&
           bad_far == KERR_INVALID && bad_free == KERR_INVALID && leased == 0 &&
           again == KERR_BUSY && other == KERR_BUSY && seen && owner_return == KERR_NOT_FOUND &&
           lessee_saw && lessee_own == KERR_NOT_FOUND && lessee_first == 0 &&
           lessee_second == KERR_NOT_FOUND && relet && ended_back && SceneLessee() == 0;
}

static volatile int32_t trap_code, trap_back, trap_kept, trap_second;

/* Review Focus 7: the lessee traps after writing the scene; the lease returns with the scene and
 * its presentation as they were, and a second lease works. */
static void trap_owner(void)
{
    int32_t child;

    lend_fx_own_console();
    GraphicsAcquire();
    switch_fx_take_display();
    *CONS32_PRESENT_ORIGIN = ORIGIN_MARK;
    *CONS32_PRESENT_CONTROL = 1;
    child = start_lessee();
    SceneLease(child);
    lessee_go = 1;
    trap_code = TaskWait(child);
    trap_back = SceneLessee() == 0;
    trap_kept = *CONS32_VIDEO_SCENE_SIZE == SCENE_SIZE_MARK &&
                *CONS32_PRESENT_ORIGIN == ORIGIN_MARK && *CONS32_PRESENT_CONTROL == 1;
    lessee_trap = 0;
    reset();
    child = start_lessee();
    trap_second = SceneLease(child) == 0 && SceneLessee() == child;
    lessee_go = 2;
    TaskWait(child);
    TaskExit(0);
}

bool test_scene_lease_trap(void)
{
    reset();
    lessee_trap = 1;
    lend_fx_run(&trap_owner);
    *CONS32_VIDEO_SCENE_SIZE = CONS32_PACK_XY(640, 480);
    return trap_code == -1 && trap_back && trap_kept && trap_second && SceneLessee() == 0;
}

static volatile int32_t borrower_in, borrow_cleared, borrower_lease, moving_child;

/* A borrower owns graphics, so it may lease in turn: it finds the lender's lease gone and leases
 * the same lessee, which its end returns. */
static void scene_borrower(void)
{
    if (GraphicsAcquire() == 0) {
        borrow_cleared = SceneLessee() == 0;
        borrower_lease = SceneLease(moving_child) == 0 && SceneLessee() == moving_child;
        borrower_in = 1;
    }
    lend_fx_wait(&lessee_done, 2000);
}

static volatile int32_t text_kept, lend_back, lend_relet, borrower_back, end_lease, end_back;

/* The owner's authority: a text console over it keeps the lease, a borrow of its screen returns
 * it, the borrower leases in turn and its end returns that lease; the owner's end returns it. */
static void moving_owner(void)
{
    int32_t child, borrower;

    lend_fx_own_console();
    GraphicsAcquire();
    switch_fx_take_display();
    child = start_lessee();
    moving_child = child;
    SceneLease(child);
    switch_fx_function(1);
    text_kept = switch_fx_text() && SceneLessee() == child;
    switch_fx_key(SCANCODE_F12);
    GraphicsLend(1);
    borrower = lend_fx_spawn_on_console(&scene_borrower, "borrower", TASK_BACKGROUND);
    lend_fx_wait(&borrower_in, 2000);
    lend_back = borrower_in && borrow_cleared && borrower_lease;
    lend_relet = SceneLease(child) == KERR_NOT_FOUND;
    lessee_done = 1;
    TaskWait(borrower);
    borrower_back = SceneLessee() == 0;
    lend_fx_event(500);
    lend_fx_event(500);
    GraphicsLend(0);
    end_lease = SceneLease(child);
    TaskExit(0);
}

bool test_scene_lease_owner_moves(void)
{
    reset();
    lessee_trap = 0;
    borrower_in = 0;
    borrow_cleared = 0;
    borrower_lease = 0;
    lend_fx_run(&moving_owner);
    end_back = SceneLessee() == 0;
    lessee_go = 2;
    TaskWait(moving_child);
    lend_fx_no_worker();
    return text_kept && lend_back && lend_relet && borrower_back && end_lease == 0 && end_back;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
