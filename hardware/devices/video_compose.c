/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_internal.h"

#include "gfx2_internal.h"
#include "video_extension_internal.h"
#include "video_regions.h"

#include <string.h>

enum video_presentation_target {
    COPPER_PRESENT_CONTROL,
    COPPER_PRESENT_ORIGIN,
    COPPER_PRESENT_CLIP_ORIGIN,
    COPPER_PRESENT_CLIP_SIZE,
    COPPER_PRESENT_KEY,
    COPPER_PRESENT_TARGETS,
};

typedef struct {
    uint32_t words[COPPER_PRESENT_TARGETS];
    const uint8_t *front;
    uint32_t front_size;
} VideoPresentation;

static Video_Box video_rect(uint32_t origin, uint32_t size, int32_t scale)
{
    int32_t left = video_signed_halfword(origin);
    int32_t top = video_signed_halfword(origin >> 16);
    return (Video_Box){
        left,
        top,
        left + scale * (int32_t)(size & 0xffff),
        top + scale * (int32_t)(size >> 16),
    };
}

static void compose_raster_row(const uint8_t *palette, const uint8_t *raster, uint8_t *rgb,
                               uint32_t width)
{
    for (uint32_t i = 0; i < width; i++) {
        video_store_rgb(rgb + 3 * i, palette + 4 * raster[i]);
    }
}

static void compose_scene_row(const VideoPresentation *presentation, const uint8_t *palette,
                              const uint8_t *raster, uint8_t *rgb, int32_t y, int32_t width)
{
    uint32_t control = presentation->words[COPPER_PRESENT_CONTROL];
    if ((control & 1) == 0 || presentation->front == NULL) {
        return;
    }

    int32_t scale = (control & 2) != 0 ? 2 : 1;
    Video_Box scene =
        video_rect(presentation->words[COPPER_PRESENT_ORIGIN], presentation->front_size, scale);
    Video_Box clip = video_rect(presentation->words[COPPER_PRESENT_CLIP_ORIGIN],
                                presentation->words[COPPER_PRESENT_CLIP_SIZE], 1);
    Video_Box window =
        video_intersect(video_intersect(scene, clip), (Video_Box){0, y, width, y + 1});
    if (window.top >= window.bottom) {
        return;
    }

    uint32_t key = presentation->words[COPPER_PRESENT_KEY];
    const uint8_t *row = presentation->front + CONS32_SCENE_STRIDE * ((y - scene.top) / scale);
    for (int32_t x = window.left; x < window.right; x++) {
        if (raster[x] == key) {
            uint8_t index = row[(x - scene.left) / scale];
            video_store_rgb(rgb + 3 * x, palette + 4 * index);
        }
    }
}

static VideoPresentation presentation_base(const uint8_t *state)
{
    VideoPresentation presentation;
    if (graphics_is_v2(state)) {
        presentation.front = gfx2_front_scene(state);
        presentation.front_size = gfx2_word(state, GFX2_SCENE_SIZE);
    } else {
        presentation.front =
            state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES * video_read(state, VIDEO_FRONT);
        presentation.front_size = video_read(state, VIDEO_FRONT_SIZE);
    }
    for (uint32_t target = 0; target < COPPER_PRESENT_TARGETS; target++) {
        enum video_word word = (enum video_word)(VIDEO_DISPLAY_CONTROL + target);
        presentation.words[target] = video_read(state, word);
    }
    return presentation;
}

/* Everything the display Copper can move, as it stands on the current raster row. */
typedef struct {
    VideoPresentation presentation;
    uint32_t glyph_words[VIDEO_COPPER_GLYPH_TARGETS];
    VideoGlyphFrame glyphs;
    /* The glyph plane exists in raster 1 only. */
    bool glyph_plane, glyphs_shown, glyphs_moved;
    VideoRegionTable regions;
} VideoDisplayRow;

static void display_begin(const uint8_t *state, VideoDisplayRow *display, uint32_t width,
                          uint32_t height)
{
    display->presentation = presentation_base(state);
    display->glyph_plane = width == CONS32_HIRES_WIDTH;
    video_glyph_display_words(state, display->glyph_words);
    display->glyphs_shown = display->glyph_plane &&
                            video_glyph_frame_from(state, display->glyph_words, &display->glyphs);
    display->glyphs_moved = false;
    video_region_begin(state, &display->regions, width, height);
}

static void display_moves(const uint8_t *state, VideoCopperCursor *cursor, uint32_t row,
                          VideoDisplayRow *display, uint8_t *raster_palette, uint8_t *scene_palette)
{
    uint32_t target, value;
    while (video_copper_next(cursor, row, &target, &value)) {
        if (target < COPPER_PRESENT_TARGETS) {
            display->presentation.words[target] = value;
        } else if (target < VIDEO_COPPER_GLYPH + VIDEO_COPPER_GLYPH_TARGETS) {
            display->glyph_words[target - VIDEO_COPPER_GLYPH] = value;
            display->glyphs_moved = true;
        } else if (target < VIDEO_COPPER_REGION) {
            /* Targets 008-03F are invalid: the scan refuses any list that names them, so a
             * valid cursor never yields one. Skipping keeps the glyph index in bounds anyway. */
            continue;
        } else if (target < VIDEO_COPPER_RASTER_PALETTE) {
            video_region_move(&display->regions, target - VIDEO_COPPER_REGION, value);
        } else if (target < VIDEO_COPPER_SCENE_PALETTE) {
            le_write(raster_palette + 4 * (target - VIDEO_COPPER_RASTER_PALETTE), value);
        } else {
            le_write(scene_palette + 4 * (target - VIDEO_COPPER_SCENE_PALETTE), value);
        }
    }

    /* A move takes effect from its own row, so a glyph move can split a cell row. */
    if (display->glyphs_moved) {
        bool enabled = video_glyph_frame_from(state, display->glyph_words, &display->glyphs);
        display->glyphs_shown = display->glyph_plane && enabled;
        display->glyphs_moved = false;
    }
    if (display->regions.moved) {
        video_region_settle(&display->regions);
    }
}

static void compose_planes(const uint8_t *state, const uint8_t *raster, uint8_t *rgb,
                           uint32_t width, uint32_t height)
{
    VideoDisplayRow display;
    display_begin(state, &display, width, height);
    VideoCopperCursor cursor = video_copper_begin(state, true);
    const uint8_t *raster_palette = state + CONS32_PALETTE_OFFSET;
    const GraphicsLayout *layout = graphics_layout(state);
    const uint8_t *scene_palette = state + layout->scene_palette + VIDEO_PALETTE_BYTES;
    uint8_t raster_overrides[VIDEO_PALETTE_BYTES];
    uint8_t scene_overrides[VIDEO_PALETTE_BYTES];
    uint8_t region_row[CONS32_HIRES_WIDTH];
    if (cursor.bank != NULL) {
        memcpy(raster_overrides, state + layout->copper_palette, VIDEO_PALETTE_BYTES);
        memcpy(scene_overrides, scene_palette, VIDEO_PALETTE_BYTES);
        raster_palette = raster_overrides;
        scene_palette = scene_overrides;
    }

    for (uint32_t y = 0; y < height; y++) {
        uint8_t *rgb_row = rgb + 3 * width * y;
        display_moves(state, &cursor, y, &display, raster_overrides, scene_overrides);
        /* The scene's key test sees the raster as the regions show it. */
        const uint8_t *raster_row = video_region_row(&display.regions, raster, y, region_row);
        compose_raster_row(raster_palette, raster_row, rgb_row, width);
        compose_scene_row(&display.presentation, scene_palette, raster_row, rgb_row, (int32_t)y,
                          (int32_t)width);
        if (display.glyphs_shown) {
            video_glyph_compose_row(&display.glyphs, raster_palette, rgb_row, (int32_t)y, width);
        }
    }
}

/* The displayed raster: a V1 surface, or the front raster page in VRAM (peripherals v14). */
static const uint8_t *front_raster(const uint8_t *state, bool hires)
{
    if (graphics_is_v2(state)) {
        return gfx2_front_raster(state);
    }
    enum video_surface surface = video_raster_surface(state, hires, true);
    return state + video_surface_region(surface).offset;
}

uint32_t cons32_video_compose(const uint8_t *state, uint8_t *rgb, uint32_t capacity,
                              uint32_t *width, uint32_t *height)
{
    bool hires = video_read(state, VIDEO_RASTER) == 1;
    uint32_t w = hires ? CONS32_HIRES_WIDTH : CONS32_SCREEN_WIDTH;
    uint32_t h = hires ? CONS32_HIRES_HEIGHT : CONS32_SCREEN_HEIGHT;
    if (capacity < 3 * w * h) {
        return 0;
    }

    uint32_t mode = reg_read(state, MODE);
    if (hires || mode != 1) {
        const uint8_t *raster = front_raster(state, hires);
        if (raster != NULL) {
            compose_planes(state, raster, rgb, w, h);
        } else {
            memset(rgb, 0, 3 * w * h);
        }
    }
    if (!hires && (mode == 1 || mode == 2)) {
        video_draw_text(state, rgb, mode == 1);
    }

    *width = w;
    *height = h;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
