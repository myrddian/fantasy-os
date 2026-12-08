/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

/* BlitWait (spec/abi/kernel-v6.md). A raw fill of 1024 × 256 scratch bytes takes
 * 32 + 8 × 256 + 2 × 256 × 512 = 264,224 edges, more than one 160,000-edge timer tick, so the
 * clock must advance while the caller sleeps. */
#define SCRATCH_FILL_EDGES 264224u

static volatile bool waiter_started;
static volatile bool waiter_woke;

static bool start_fill(uint32_t color)
{
    *CONS32_BLIT_DST = (uint32_t)CONS32_BLIT_SCRATCH;
    *CONS32_BLIT_DST_XY = 0;
    *CONS32_BLIT_DST_STRIDE = 1024;
    *CONS32_BLIT_SIZE = CONS32_PACK_XY(1024, 256);
    *CONS32_BLIT_COLOR = color;
    *CONS32_BLIT_START = CONS32_BLIT_FILL;
    return CONS32_BLIT_RESULT(*CONS32_BLIT_STATUS) == 0 && *CONS32_BLIT_EDGES == SCRATCH_FILL_EDGES;
}

static bool blit_busy(void)
{
    return (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0;
}

bool test_blit_wait(void)
{
    if ((*CONS32_IRQ_ENABLE & CONS32_IRQ_BLIT) == 0 || BlitWait() != 0) {
        return false;
    }
    uint32_t before = TimeMs();
    if (!start_fill(0x5A) || !blit_busy()) {
        return false;
    }
    int32_t result = BlitWait();
    uint32_t after = TimeMs();

    /* The handler acknowledged source 7, and the timer kept ticking during the sleep. */
    return result == 0 && !blit_busy() && *CONS32_BLIT_REMAINING == 0 && after > before &&
           (*CONS32_IRQ_PENDING & CONS32_IRQ_BLIT) == 0 && CONS32_BLIT_SCRATCH[0] == 0x5A &&
           CONS32_BLIT_SCRATCH[262143] == 0x5A && BlitWait() == 0;
}

static void doomed_wait(void)
{
    if (!start_fill(0x33)) {
        TaskExit(90);
    }
    waiter_started = true;
    BlitWait();
    waiter_woke = true;
}

/* A task killed while it sleeps in BlitWait leaves the waiter list, and later waits work. */
bool test_blit_wait_kill(void)
{
    waiter_started = false;
    waiter_woke = false;
    int32_t id = TaskSpawnFn(&doomed_wait, "blitdoom", TASK_BACKGROUND, 1);
    if (id <= 0) {
        return false;
    }
    for (uint32_t poll = 0; poll < 6 && !waiter_started; poll++) {
        TaskSleep(1);
    }
    bool ok = waiter_started && blit_busy() && TaskKill(id) == 0 && TaskWait(id) == -1;
    ok = ok && BlitWait() == 0 && !blit_busy() && !waiter_woke;
    ok = ok && start_fill(0x44) && BlitWait() == 0 && !blit_busy();
    return ok && CONS32_BLIT_SCRATCH[1000] == 0x44 && !waiter_woke;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
