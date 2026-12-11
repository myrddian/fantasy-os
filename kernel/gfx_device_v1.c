/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx_device.h"

#include "graphics_lend.h"

/* The V1 device's half of the layer: the Blitter's registers of peripherals v13 and earlier,
 * which peripherals v14 retires. The writes and the settle are kernel v6's, moved here unchanged. */

#define SETTLE_FRAMES 8u /* frames a buffered mode or a flip is waited for */
#define VIDEO_RENDER_BUSY 1u

/* GRAPHICS_RELEASE, then the Blitter queue cancelled, so the next owner's first queue starts at
 * once without the one-shot vertical-blank bit. */
void gfx_v1_release(void)
{
    *CONS32_GRAPHICS_RELEASE = 1;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
}

/* BLIT_MODE replace and BLIT_QUEUE_CONTROL clear (ADR 0028 A3). */
void gfx_v1_start(void)
{
    *CONS32_BLIT_MODE = 0;
    *CONS32_BLIT_QUEUE_CONTROL = 0;
}

bool gfx_v1_quiet(void)
{
    return (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) == 0;
}

/* The Blitter idle, no graphics sequencer job draining, a vertical blank past, which ends the
 * buffered modes and Copper lists a release cleared, and no scene render, which would refuse
 * writes to tile RAM and the maps. Called without the lock. */
bool gfx_v1_settle(void)
{
    BlitWait();
    save_wait_drained();
    WaitFrame();
    for (uint32_t frames = 0; frames < SETTLE_FRAMES; frames++) {
        if ((*CONS32_VIDEO_STATUS & 3u) != VIDEO_RENDER_BUSY) {
            break;
        }
        WaitFrame();
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
