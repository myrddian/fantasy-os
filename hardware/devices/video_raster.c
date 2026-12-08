/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_raster.h"

#include "video_blit.h"

uint64_t video_flip_request(uint8_t *state, uint32_t value)
{
    uint32_t active = video_extension_read(state, VIDEO_BUFFER_ACTIVE);
    uint32_t requested = video_extension_read(state, VIDEO_BUFFER_REQUESTED);
    if (value == 0 || (value & ~(active & requested)) != 0) {
        return BUS_REFUSAL(VALUE);
    }

    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING);
    video_extension_write(state, VIDEO_BUFFER_PENDING, pending | value);
    return CONS32_BUS_READY;
}

uint64_t video_graphics_release(uint8_t *state, uint32_t value)
{
    if (value != 1) {
        return BUS_REFUSAL(VALUE);
    }
    video_extension_write(state, VIDEO_SCENE_COPPER_SELECT, 0);
    video_extension_write(state, VIDEO_DISPLAY_COPPER_SELECT, 0);
    video_extension_write(state, VIDEO_BUFFER_REQUESTED, 0);
    video_extension_write(state, VIDEO_BUFFER_PENDING, 0);
    video_blit_queue_release(state);
    return CONS32_BUS_READY;
}

void video_raster_vblank(uint8_t *state)
{
    uint32_t requested = video_extension_read(state, VIDEO_BUFFER_REQUESTED);
    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING) & requested;
    video_extension_write(state, VIDEO_BUFFER_ACTIVE, requested);

    if (!video_blit_busy(state) && pending != 0) {
        uint32_t front = video_extension_read(state, VIDEO_BUFFER_FRONT);
        video_extension_write(state, VIDEO_BUFFER_FRONT, front ^ pending);
        if (pending & 1) {
            uint32_t count = video_extension_read(state, VIDEO_FLIPS_640);
            video_extension_write(state, VIDEO_FLIPS_640, count + 1);
        }
        if (pending & 2) {
            uint32_t count = video_extension_read(state, VIDEO_FLIPS_1024);
            video_extension_write(state, VIDEO_FLIPS_1024, count + 1);
        }
        pending = 0;
    }
    video_extension_write(state, VIDEO_BUFFER_PENDING, pending);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
