/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

#include <string.h>

static void draw_background(const uint8_t *state, uint8_t *back, uint32_t layer,
                            uint32_t scene_size, const VideoSceneRow *rows)
{
    uint32_t width = scene_size & 0xffff;
    uint32_t height = scene_size >> 16;
    for (uint32_t y = 0; y < height; y++) {
        uint8_t *row = back + y * CONS32_SCENE_STRIDE;
        for (uint32_t x = 0; x < width; x++) {
            uint32_t pixel = video_background_sample_row(state, &rows[y], layer, x, y);
            if (pixel != 0) {
                row[x] = (uint8_t)pixel;
            }
        }
    }
}

static void draw_backdrop(const uint8_t *state, uint8_t *back, uint32_t size,
                          const VideoSceneRow *rows)
{
    uint32_t width = size & 0xffff;
    uint32_t height = size >> 16;
    uint32_t base = video_read(state, VIDEO_BACKDROP);
    memset(back, (int)base, CONS32_SCENE_BYTES);
    /* The inactive part of the scene buffer retains the normal backdrop fill. */
    for (uint32_t y = 0; y < height; y++) {
        uint32_t backdrop = rows[y].values[COPPER_BACKDROP];
        if (backdrop != base) {
            memset(back + y * CONS32_SCENE_STRIDE, (int)backdrop, width);
        }
    }
}

static void draw_sprite(const uint8_t *state, uint8_t *back, const uint8_t *descriptor,
                        uint32_t scene_size)
{
    Video_Box box;
    if (video_sprite_box(descriptor, scene_size, &box) == 0) {
        return;
    }
    for (int32_t y = box.top; y < box.bottom; y++) {
        uint8_t *row = back + y * CONS32_SCENE_STRIDE;
        for (int32_t x = box.left; x < box.right; x++) {
            uint32_t pixel = video_sprite_sample(state, descriptor, x, y);
            if (pixel != 0) {
                row[x] = (uint8_t)pixel;
            }
        }
    }
}

void video_plan_sprites(const uint8_t *state, uint32_t scene_size, Sprite_Plan *plan)
{
    const uint8_t *sprites = state + CONS32_SPRITE_OFFSET;
    *plan = (Sprite_Plan){0};

    for (uint32_t i = 0; i < VIDEO_SPRITE_COUNT; i++) {
        const uint8_t *descriptor = sprites + VIDEO_SPRITE_BYTES * i;
        if (!(le_read(descriptor + 12) & VIDEO_SPRITE_ENABLE)) {
            continue;
        }

        Video_Box box;
        uint32_t cost = video_sprite_box(descriptor, scene_size, &box);
        /* Once the prefix ends, even later sprites with no visible pixels drop. */
        if (plan->dropped != 0 || cost > CONS32_SPRITE_BUDGET - plan->samples) {
            plan->dropped++;
            continue;
        }

        plan->accepted[i / 8] |= (uint8_t)(1u << (i % 8));
        plan->accepted_count++;
        plan->samples += cost;
    }
    plan->drawn = plan->accepted_count;
}

void video_render(uint8_t *state, const Sprite_Plan *plan)
{
    uint32_t index = video_read(state, VIDEO_FRONT) ^ 1;
    uint8_t *back = state + CONS32_SCENE_OFFSET + index * CONS32_SCENE_BYTES;
    uint32_t size = video_read(state, VIDEO_BACK_SIZE);
    uint32_t bg0 = video_read(state, VIDEO_BG0_CONTROL);
    uint32_t bg1 = video_read(state, VIDEO_BG1_CONTROL);
    const uint8_t *sprites = state + CONS32_SPRITE_OFFSET;

    VideoSceneRow rows[CONS32_SCREEN_HEIGHT];
    video_copper_scene_rows(state, rows, size >> 16);
    draw_backdrop(state, back, size, rows);
    /* Draw back to front so opaque pixels replace lower-ranked samples. */
    for (uint32_t p = 4; p > 0; p--) {
        uint32_t priority = p - 1;
        uint32_t background_control = 1 + 2 * priority;
        if ((bg1 & 7) == background_control) {
            draw_background(state, back, 1, size, rows);
        }
        if ((bg0 & 7) == background_control) {
            draw_background(state, back, 0, size, rows);
        }
        for (uint32_t i = VIDEO_SPRITE_COUNT; i > 0; i--) {
            uint32_t sprite = i - 1;
            if (!(plan->accepted[sprite / 8] & (1u << (sprite % 8)))) {
                continue;
            }
            const uint8_t *descriptor = sprites + VIDEO_SPRITE_BYTES * sprite;
            if (((le_read(descriptor + 12) >> 4) & 3) == priority) {
                draw_sprite(state, back, descriptor, size);
            }
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
