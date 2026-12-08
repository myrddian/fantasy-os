/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "switch_fixture.h"

#include "../graphics_lend.h"
#include "../vcon.h"

/* Console switching while the screen is lent (spec/abi/kernel-v6.md#console-switching): a text
 * console over a borrower, then Ctrl+Alt+F12, holds the borrower with its own display in the save
 * (Review Focus 6), and a borrow while a text console is shown over the lender keeps the lender's
 * own display. */

#define PALETTE_RUN 7u /* the save run of the raster palette (graphics_save.c) */

static volatile int32_t text_over, held_once, saved_own, resumed, child_code;

/* Review Focus 6: with a borrower on the screen, Ctrl+Alt+F<n> shows console n in text mode, and
 * Ctrl+Alt+F12 then gives the borrower its display back before the hold saves it, so the save
 * holds the borrower's palette and not the text one, and the lender gets the screen and one held
 * event. */
static void focus_lender(void)
{
    int32_t child = hold_fx_start_filler();
    int32_t mine = sched_current()->vcon->id;
    int32_t shown_id = mine <= 9 ? mine : VCON_SYSTEM;
    GraphicsHold *h;

    CONS32_PALETTE[5] = 0x00123456u; /* the borrower's theme, as the borrower would set it */
    switch_fx_function(shown_id);
    text_over = switch_fx_text() && vcon_shown() == shown_id && lend_borrower() != NULL &&
                hold_of(lend_borrower()) == NULL;
    switch_fx_key(SCANCODE_F12);
    held_once = lend_fx_event(3000) == LEND_EVENT(LEND_HELD, child) && lend_fx_event(200) == 0 &&
                lend_fx_lender_display() && vcon_shown() == mine;
    h = hold_of(task_get((uint32_t)child));
    saved_own = h != NULL && save_run(h, PALETTE_RUN)[5] == 0x00123456u &&
                save_run(h, PALETTE_RUN)[200] == 0x00ABCDEFu;
    resumed = GraphicsResume(child) == 0 && lend_fx_event(500) == LEND_EVENT(LEND_LENT, child);
    hold_fx_go = 1;
    child_code = TaskWait(child);
    TaskExit(0);
}

bool test_console_switch_borrower(void)
{
    int32_t id;

    hold_fx_reset(false);
    hold_fx_direct = 1;
    lend_fx_console_display();
    id = TaskSpawnFn(&focus_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return text_over && held_once && saved_own && resumed && child_code == 7 &&
           graphics_owner() == NULL;
}

static volatile int32_t borrowed, lender_texted, lender_back;

static void quick_borrower(void)
{
    borrowed = GraphicsAcquire() == 0;
    TaskExit(0);
}

/* The next type-9 event of subtype within a second, skipping others. */
static bool lend_event(uint32_t subtype, int32_t task)
{
    for (int32_t i = 0; i < 3; i++) {
        if (lend_fx_event(1000) == LEND_EVENT(subtype, task)) {
            return true;
        }
    }
    return false;
}

/* A borrow while a text console is shown over the lender: the lender's own display goes back
 * first, so the borrower's end returns raster 1 with the lender's theme, not text mode. */
static void text_lender(void)
{
    int32_t child;

    lend_fx_own_console();
    GraphicsAcquire();
    switch_fx_take_display();
    GraphicsLend(1);
    switch_fx_function(VCON_SYSTEM);
    lender_texted = switch_fx_text();
    child = lend_fx_spawn_on_console(&quick_borrower, "borrower", TASK_INTERACTIVE);
    TaskWait(child);
    lender_back = lend_event(LEND_RETURNED, child) && switch_fx_theme_holds(switch_fx_theme(4)) &&
                  *CONS32_PRESENT_KEY == LEND_FX_KEY && graphics_owner() == sched_current();
    GraphicsLend(0);
    TaskExit(0);
}

bool test_console_switch_borrow(void)
{
    int32_t id;

    borrowed = lender_texted = lender_back = 0;
    lend_fx_console_display();
    id = TaskSpawnFn(&text_lender, "lender", TASK_INTERACTIVE, 1);
    if (id <= 0 || TaskWait(id) != 0) {
        return false;
    }
    lend_fx_tidy();
    return borrowed && lender_texted && lender_back && lend_fx_no_worker() &&
           graphics_owner() == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
