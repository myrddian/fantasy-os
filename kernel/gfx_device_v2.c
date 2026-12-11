/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx_device_internal.h"

#include "block.h"

#include <cons32_gfx2.h>

/* The Graphics V2 device's half of the layer (peripherals v14, spec/abi/kernel-v9.md). It names
 * no retired address: only GRAPHICS_RELEASE, GFX_STATUS, UPLOAD_STATUS and the working banks. */

#define DESCRIPTOR_WORDS (CONS32_GFX2_SLOTS * CONS32_GFX2_SLOT_WORDS)

/* GRAPHICS_RELEASE alone (§Stopping): STOP set, ONCE clear, an unstarted commit discarded and an
 * open upload aborted. A frame in flight completes and is published. */
void gfx_v2_release(void)
{
    *CONS32_GRAPHICS_RELEASE = 1;
}

/* Quiet (kernel v9 §BlitWait): no frame running or complete, no commit validating or pending,
 * and no upload open or draining. */
bool gfx_v2_quiet(void)
{
    uint32_t status = *CONS32_GFX2_STATUS;
    uint32_t commit = CONS32_GFX2_COMMIT_STATE(status);

    return CONS32_GFX2_FRAME_STATE(status) == CONS32_GFX2_FRAME_IDLE &&
           (commit == CONS32_GFX2_COMMIT_NONE || commit == CONS32_GFX2_COMMIT_REFUSED) &&
           CONS32_GFX2_UPLOAD_STATE(*CONS32_GFX2_UPLOAD_STATUS) == CONS32_GFX2_UPLOAD_IDLE;
}

/* Ruling K5: a vertical blank at a time. After GFX_SETTLE_FRAMES blanks a device that is still
 * not quiet is a fault, named once on the caller's console; the caller decides whether to wait
 * on. Called without the lock. */
bool gfx_v2_settle(void)
{
    for (uint32_t frames = 0; frames < GFX_SETTLE_FRAMES; frames++) {
        if (gfx_v2_quiet()) {
            return true;
        }
        WaitFrame();
    }
    if (gfx_v2_quiet()) {
        return true;
    }
    Print("graphics: the device has not settled in %u frames; still waiting\n", GFX_SETTLE_FRAMES);
    return false;
}

/* Zeroes count words with interrupts off. A word the device refuses is stored again singly, as
 * graphics_reset_regions does. */
void gfx_v2_zero_step(volatile uint32_t *words, uint32_t count)
{
    uint32_t left = kernel_fill_words(words, 0, count);

    for (uint32_t i = count - left; i < count; i++) {
        words[i] = 0;
    }
}

static void zero_bank(volatile uint32_t *bank, uint32_t words)
{
    for (uint32_t done = 0; done < words; done += GFX_ZERO_STEP_WORDS) {
        gfx_v2_zero_step(bank + done, GFX_ZERO_STEP_WORDS);
        kernel_window();
    }
}

/* Both working banks, in steps under the lock with an interrupt window between them (ADR 0028
 * Amendment 1). The kernel writes them only while it is the only writer (kernel v9
 * §Arbitration of the working set), so no step needs to see the others. */
void gfx_v2_zero_set(void)
{
    kernel_lock();
    zero_bank(CONS32_GFX2_SLOT(0), DESCRIPTOR_WORDS);
    zero_bank(CONS32_GFX2_LIST, CONS32_GFX2_LIST_WORDS);
    kernel_unlock();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
