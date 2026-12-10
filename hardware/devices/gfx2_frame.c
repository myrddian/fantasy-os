/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_internal.h"
#include "video_stage.h"

/* The video tick of a V2 machine. Until the frame model lands it runs only the vertical-blank
 * display latch (step 4) and step 7 of peripherals v14, and never a V1 engine. */
VideoListOwner gfx2_tick(uint8_t *state, bool list_enabled)
{
    uint32_t accumulator = video_read(state, VIDEO_ACCUMULATOR) + VIDEO_REFRESH_HZ;
    if (accumulator < VIDEO_CLOCK_HZ) {
        video_write(state, VIDEO_ACCUMULATOR, accumulator);
        return (VideoListOwner){0};
    }
    video_write(state, VIDEO_ACCUMULATOR, accumulator - VIDEO_CLOCK_HZ);

    /* Step 4. An armed sequencer stage is latched first, as in v12. */
    VideoListOwner published = {0};
    if (list_enabled) {
        published = video_stage_latch(state, video_read(state, VIDEO_FRAME) + 1);
    }
    video_display_latch(state);
    /* While a frame is RUNNING the Display Copper selection is not latched (ruling R5). */
    if (gfx2_word(state, GFX2_FRAME_STATE) != GFX2_FRAME_RUNNING) {
        video_copper_latch_display(state);
    }

    /* Step 7. */
    video_write(state, VIDEO_FRAME, video_read(state, VIDEO_FRAME) + 1);
    irq_raise(state, IRQ_VBLANK);
    return published;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
