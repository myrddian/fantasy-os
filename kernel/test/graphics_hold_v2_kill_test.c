/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "gfx2_fixture.h"

#include "../gfx_device.h"
#include "../graphics_lend.h"

/* A borrower killed during a V2 hold or resume (spec/abi/kernel-v9.md §The hold, §GraphicsResume):
 * the bind frame's hook kills it before the commit, with the commit pending, or after the
 * publication, and the hold's hook kills it just before and just after HOLD reads its restores
 * flag. A hold then ends with the lender owning its display and 0900xx02, or 0901xx03 for a
 * borrower whose flag was found clear, and nobody is left waiting; a resume returns -4 with the
 * lender's display back, the working set zero, the epoch raised once and GFX_CONTROL 3. Each
 * passes at once on V1. */

#define EVENT_MS 3000u
#define RESUME 7u /* kill during the resume's bind frame, at its pending step */
#define KEEP_READ 3u /* after HOLD read the restores flag */
#define BEFORE_KEEP 4u /* before HOLD reads it */

static volatile int32_t borrower_ready, borrower_id;
static volatile bool restores;
static volatile uint32_t kill_step, kill_checks;
static volatile bool killed;

static void check(uint32_t bit, bool ok)
{
    if (!ok) {
        kill_checks |= 1u << bit;
    }
}

static bool banks_zero(void)
{
    return CONS32_GFX2_SLOT(1)[0] == 0 && CONS32_GFX2_SLOT(32)[1] == 0 &&
           CONS32_GFX2_LIST[0] == 0 && CONS32_GFX2_LIST[1] == 0;
}

static void kill_at(uint32_t step)
{
    if (step == kill_step && !killed) {
        killed = true;
        TaskKill(borrower_id);
    }
}

static void borrower(void)
{
    if (GraphicsAcquire() != 0 || (restores && GraphicsRestores(1) != 0)) {
        TaskExit(90);
    }
    *CONS32_VIDEO_RASTER = 0;
    borrower_ready = 1;
    for (;;) {
        TaskSleep(10);
    }
}

/* The lender's checks once the screen is its own again: its display, the device stopped with
 * ONCE kept, the working set zero; and that a resume's failure raised the epoch once. */
static void check_back(uint32_t base, uint32_t epoch)
{
    check(base, GraphicsOwned() == 1 && *CONS32_VIDEO_RASTER == 1u);
    check(base + 1u, banks_zero() && *CONS32_GFX2_CONTROL == (CONS32_GFX2_STOP | CONS32_GFX2_ONCE));
    check(base + 2u, GraphicsEpoch() == epoch);
}

static void lender(void)
{
    if (GraphicsAcquire() != 0 || GraphicsLend(1) != 0) {
        TaskExit(90);
    }
    *CONS32_VIDEO_RASTER = 1;
    lend_fx_own_console();
    borrower_id = lend_fx_spawn_on_console(&borrower, "borrower", TASK_INTERACTIVE);
    check(0, lend_fx_event(EVENT_MS) == LEND_EVENT(LEND_LENT, borrower_id) &&
                 lend_fx_wait(&borrower_ready, EVENT_MS));
    uint32_t epoch = GraphicsEpoch();
    lend_fx_hold_key();
    uint32_t held = LEND_EVENT(LEND_HELD, borrower_id);
    uint32_t ended = LEND_EVENT(LEND_RETURNED, borrower_id) | LEND_NO_SPACE;
    check(1, lend_fx_event(EVENT_MS) == (restores || kill_step != KEEP_READ ? held : ended));
    check_back(2, epoch + 1u);
    if (kill_step == RESUME) {
        kill_step = 1;
        check(5, GraphicsResume(borrower_id) == KERR_INVALID && killed);
        check_back(6, epoch + 2u);
    } else {
        check(5, killed);
    }
    check(9, TaskWait(borrower_id) == -1);
    TaskExit(0);
}

/* One cycle with the kill at step, of a borrower that has declared GraphicsRestores(1) or not;
 * afterwards another task's claim works, so nothing waits. */
static bool cycle(uint32_t step, bool declared)
{
    restores = declared;
    borrower_ready = borrower_id = 0;
    kill_checks = 0;
    killed = false;
    kill_step = step;
    kernel_bind_hook = &kill_at;
    lend_fx_console_display();
    int32_t id = TaskSpawnFn(&lender, "lender", TASK_INTERACTIVE, 1);
    bool ended = id > 0 && TaskWait(id) == 0;
    kernel_bind_hook = NULL;
    int32_t next = TaskSpawnFn(&lend_fx_acquire_exit, "acquirer", TASK_INTERACTIVE, 1);
    bool claimed = next > 0 && TaskWait(next) == 0;
    lend_fx_tidy();
    if (kill_checks != 0) {
        console_print("hold kill step %u: checks %x\n", step, kill_checks);
    }
    return ended && claimed && kill_checks == 0;
}

bool test_graphics_hold_v2_killed(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    /* A borrower that never declared restores: killed once HOLD has found its flag clear, its end
     * is a borrower's return (0901xx03); killed before, it is held as if it had (0900xx02). */
    return cycle(0, true) && cycle(1, true) && cycle(2, true) && cycle(KEEP_READ, false) &&
           cycle(BEFORE_KEEP, false);
}

bool test_graphics_resume_v2_killed(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    return cycle(RESUME, true);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
