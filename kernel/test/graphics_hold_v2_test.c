/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lend_fixture.h"

#include "gfx2_fixture.h"

#include "../gfx_device.h"
#include "../graphics_lend.h"

/* The hold and the resume with no save on a V2 machine (spec/abi/kernel-v9.md §The hold,
 * §GraphicsResume, §The bind frame): a 1024 x 768 lender holds a 640 x 480 borrower that has
 * declared GraphicsRestores(1), then resumes it, and the borrower exits. Passes at once on V1. */

#define SUBTYPE(event) ((event) & 0xFFu)
#define EVENT_MS 3000u
#define BORROWER_KEY 33u
#define BIND_COST_1024 1244547u /* kernel v9 §The bind frame */
#define BIND_COST_640 703107u
#define RED 0xFF0000u
#define GREEN 0x00FF00u

static volatile int32_t borrower_ready, borrower_go, borrower_id;
static volatile uint32_t lender_checks, epoch_hold, epoch_resume, epoch_start;

static void check(uint32_t bit, bool ok)
{
    if (!ok) {
        lender_checks |= 1u << bit;
    }
}

static bool banks_zero(void)
{
    return CONS32_GFX2_SLOT(1)[0] == 0 && CONS32_GFX2_SLOT(32)[1] == 0 &&
           CONS32_GFX2_LIST[0] == 0 && CONS32_GFX2_LIST[1023] == 0;
}

/* Takes the screen at 640 x 480 with its own registers, palettes, glyph plane and banks. */
static void borrower(void)
{
    if (GraphicsAcquire() != 0 || GraphicsRestores(1) != 0) {
        TaskExit(90);
    }
    *CONS32_VIDEO_RASTER = 0;
    *CONS32_PRESENT_KEY = BORROWER_KEY;
    *CONS32_GLYPH_CONTROL = 1;
    CONS32_PALETTE[0] = RED;
    CONS32_SCENE_PALETTE[0] = GREEN;
    CONS32_GFX2_LIST[1023] = 1;
    borrower_ready = 1;
    lend_fx_wait(&borrower_go, 4u * EVENT_MS);
    TaskExit(5);
}

/* After the hold: the lender's display, the device stopped, no glyphs, the regions reset, the
 * working set zero and the bind frame of a 1024 x 768 RASTER the last commit. */
static void check_held(uint32_t used)
{
    check(1, GraphicsOwned() == 1 && GraphicsEpoch() == epoch_hold);
    check(2, lend_fx_pool_used() == used);
    check(3, *CONS32_VIDEO_RASTER == 1u && *CONS32_PRESENT_KEY == LEND_FX_KEY);
    check(4, *CONS32_GLYPH_CONTROL == 0 && *CONS32_REGION(0, 1) == CONS32_PACK_XY(1024, 768));
    check(5, banks_zero() && (*CONS32_GFX2_CONTROL & CONS32_GFX2_STOP) != 0);
    check(6, *CONS32_GFX2_COMMIT_COST == BIND_COST_1024);
}

/* After the resume: the borrower's display, entry 0 of both palettes black, the working set
 * zero and the bind frame of a 640 x 480 RASTER the last commit. */
static void check_resumed(void)
{
    check(8, GraphicsOwned() == 0 && GraphicsEpoch() == epoch_resume);
    check(9, *CONS32_VIDEO_RASTER == 0 && *CONS32_PRESENT_KEY == BORROWER_KEY);
    check(10, CONS32_PALETTE[0] == 0 && CONS32_SCENE_PALETTE[0] == 0 && *CONS32_GLYPH_CONTROL == 0);
    check(11, banks_zero() && (*CONS32_GFX2_CONTROL & CONS32_GFX2_STOP) != 0);
    check(12, *CONS32_GFX2_COMMIT_COST == BIND_COST_640);
}

static void lender(void)
{
    if (GraphicsAcquire() != 0 || GraphicsLend(1) != 0) {
        TaskExit(90);
    }
    *CONS32_VIDEO_RASTER = 1;
    *CONS32_PRESENT_KEY = LEND_FX_KEY;
    lend_fx_own_console();
    borrower_id = lend_fx_spawn_on_console(&borrower, "borrower", TASK_INTERACTIVE);
    check(0, SUBTYPE(lend_fx_event(EVENT_MS)) == LEND_LENT && lend_fx_wait(&borrower_ready, EVENT_MS));
    uint32_t used = lend_fx_pool_used();
    epoch_start = GraphicsEpoch();
    epoch_hold = epoch_start + 1u;
    epoch_resume = epoch_start + 2u;
    lend_fx_hold_key();
    check(7, lend_fx_event(EVENT_MS) == LEND_EVENT(LEND_HELD, borrower_id));
    check_held(used);
    check(13, GraphicsResume(borrower_id) == 0);
    check_resumed();
    check(14, lend_fx_event(EVENT_MS) == LEND_EVENT(LEND_LENT, borrower_id));
    borrower_go = 1;
    check(15, lend_fx_event(4u * EVENT_MS) == LEND_EVENT(LEND_RETURNED, borrower_id));
    check(16, GraphicsOwned() == 1 && *CONS32_VIDEO_RASTER == 1u && banks_zero());
    TaskExit(TaskWait(borrower_id) == 5 ? 0 : 91);
}

bool test_graphics_hold_v2(void)
{
    if (!gfx_device_v2) {
        return true;
    }
    borrower_ready = borrower_go = borrower_id = 0;
    lender_checks = 0;
    lend_fx_console_display();
    int32_t id = TaskSpawnFn(&lender, "lender", TASK_INTERACTIVE, 1);
    bool ended = id > 0 && TaskWait(id) == 0;
    lend_fx_tidy();
    if (lender_checks != 0) {
        console_print("graphics_hold_v2: checks %x\n", lender_checks);
    }
    return ended && lender_checks == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
