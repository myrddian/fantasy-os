/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_internal.h"

#include "gfx2_internal.h"
#include "video_blit.h"
#include "video_list_tick.h"
#include "video_raster.h"
#include "video_regions.h"
#include "video_stage.h"

#include <string.h>

void video_reset(uint8_t *state)
{
    const uint32_t scene_size = (CONS32_SCREEN_HEIGHT << 16) | CONS32_SCENE_STRIDE;
    const uint32_t clip_size = (CONS32_HIRES_HEIGHT << 16) | CONS32_HIRES_WIDTH;

    memset(state + CONS32_VIDEO_OFFSET, 0, CONS32_DEVICE_BYTES - CONS32_VIDEO_OFFSET);
    video_write(state, VIDEO_SCENE_SIZE, scene_size);
    video_write(state, VIDEO_BG1_PA, 0x00010000);
    video_write(state, VIDEO_BG1_PD, 0x00010000);
    video_write(state, VIDEO_CLIP_SIZE, clip_size);
    video_write(state, VIDEO_DISPLAY_CLIP_SIZE, clip_size);
    video_write(state, VIDEO_BACK_SIZE, scene_size);
    video_write(state, VIDEO_FRONT_SIZE, scene_size);
    palette_reset(state + graphics_layout(state)->scene_palette);
    palette_reset(state + graphics_layout(state)->scene_palette + VIDEO_PALETTE_BYTES);
    cons32_video_glyph_reset(state);
    video_region_reset(state);
}

uint32_t video_render_edges(uint32_t background_samples, uint32_t sprite_samples)
{
    return VIDEO_RENDER_EDGE_COUNT(background_samples, sprite_samples);
}

uint64_t video_submit(uint8_t *state)
{
    if (video_read(state, VIDEO_STATE) != VIDEO_IDLE || video_blit_busy(state)) {
        return BUS_REFUSAL(BUSY);
    }

    uint32_t size = video_read(state, VIDEO_SCENE_SIZE);
    uint32_t enabled =
        (video_read(state, VIDEO_BG0_CONTROL) & 1) + (video_read(state, VIDEO_BG1_CONTROL) & 1);
    uint32_t background_samples = enabled * (size & 0xffff) * (size >> 16);

    Sprite_Plan plan;
    video_plan_sprites(state, size, &plan);
    video_write(state, VIDEO_BACK_SIZE, size);
    uint32_t copper_edges = video_copper_latch_scene(state);
    video_render(state, &plan);
    video_write(state, VIDEO_SPRITE_RESULT, plan.drawn | (plan.dropped << 16));
    video_write(state, VIDEO_SPRITE_SAMPLES, plan.samples);
    video_write(state, VIDEO_DROPPED, plan.dropped != 0);
    uint32_t edges = video_render_edges(background_samples, plan.samples) + copper_edges;
    video_write(state, VIDEO_RENDER_EDGES, edges);
    video_write(state, VIDEO_REMAINING, edges);
    video_write(state, VIDEO_STATE, VIDEO_BUSY);
    return CONS32_BUS_READY;
}

static void tick_render(uint8_t *state)
{
    if (video_read(state, VIDEO_STATE) != VIDEO_BUSY) {
        return;
    }

    uint32_t remaining = video_read(state, VIDEO_REMAINING);
    if (remaining > 1) {
        video_write(state, VIDEO_REMAINING, remaining - 1);
    } else {
        video_write(state, VIDEO_REMAINING, 0);
        video_write(state, VIDEO_STATE, VIDEO_READY);
    }
}

void video_display_latch(uint8_t *state)
{
    video_write(state, VIDEO_DISPLAY_CONTROL, video_read(state, VIDEO_PRESENT_CONTROL));
    video_write(state, VIDEO_DISPLAY_ORIGIN, video_read(state, VIDEO_PRESENT_ORIGIN));
    video_write(state, VIDEO_DISPLAY_CLIP_ORIGIN, video_read(state, VIDEO_CLIP_ORIGIN));
    video_write(state, VIDEO_DISPLAY_CLIP_SIZE, video_read(state, VIDEO_CLIP_SIZE));
    video_write(state, VIDEO_DISPLAY_KEY, video_read(state, VIDEO_PRESENT_KEY));
    video_glyph_vblank(state);
    video_region_vblank(state);

    uint8_t *palette = state + graphics_layout(state)->scene_palette;
    memcpy(palette + VIDEO_PALETTE_BYTES, palette, VIDEO_PALETTE_BYTES);
}

static void vertical_blank(uint8_t *state, bool list_enabled, uint32_t draw_pins)
{
    video_display_latch(state);
    video_copper_latch_display(state);

    if (video_read(state, VIDEO_STATE) == VIDEO_READY) {
        video_write(state, VIDEO_FRONT, video_read(state, VIDEO_FRONT) ^ 1);
        video_write(state, VIDEO_FRONT_SIZE, video_read(state, VIDEO_BACK_SIZE));
        video_write(state, VIDEO_PUBLISHED, video_read(state, VIDEO_PUBLISHED) + 1);
        video_write(state, VIDEO_STATE, VIDEO_IDLE);
    }

    video_raster_vblank(state);
    /* A queue waiting for this vertical blank starts after the flips (peripherals v11). */
    video_blit_queue_vblank(state, list_enabled, draw_pins);
    video_write(state, VIDEO_FRAME, video_read(state, VIDEO_FRAME) + 1);
    irq_raise(state, IRQ_VBLANK);
}

static VideoListOwner tick_video(uint8_t *state, bool list_enabled, uint32_t draw_pins)
{
    if (graphics_is_v2(state)) {
        return gfx2_tick(state, list_enabled);
    }
    uint32_t accumulator = video_read(state, VIDEO_ACCUMULATOR) + VIDEO_REFRESH_HZ;

    /* Each starting edge counts toward retirement. Either completion can publish at this VB. */
    tick_render(state);
    video_blit_tick(state, list_enabled, draw_pins);
    if (accumulator < VIDEO_CLOCK_HZ) {
        video_write(state, VIDEO_ACCUMULATOR, accumulator);
        return (VideoListOwner){0};
    }

    video_write(state, VIDEO_ACCUMULATOR, accumulator - VIDEO_CLOCK_HZ);
    VideoListOwner published = {0};
    if (list_enabled) {
        published = video_stage_latch(state, video_read(state, VIDEO_FRAME) + 1);
    }
    vertical_blank(state, list_enabled, draw_pins);
    return published;
}

void video_tick(uint8_t *state)
{
    (void)tick_video(state, false, 0);
}

VideoListOwner video_tick_lists(uint8_t *state, uint32_t draw_pins)
{
    return tick_video(state, true, draw_pins);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
