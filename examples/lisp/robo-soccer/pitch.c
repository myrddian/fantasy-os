/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ui.h"

#include <cons32_gfx.h>
#include "pitch-art.h"

#define SCENE_X 56
#define SCENE_Y 111
#define SCENE_WIDTH 272u
#define SCENE_HEIGHT 184u

static bool load_pitch(void)
{
    for (uint32_t i = 0; i < 16; i++) {
        if (gfx_scene_palette_set(i, soccer_palette[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (uint32_t offset = 0; offset < sizeof(soccer_tiles); offset += 512u) {
        uint32_t remaining = sizeof(soccer_tiles) - offset;
        uint32_t size = remaining < 512u ? remaining : 512u;
        if (gfx_tile_upload(offset / 32u, soccer_tiles + offset, size) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (uint32_t y = 0; y < SOCCER_MAP_HEIGHT; y++) {
        if (gfx_map_upload(0, y * 64u, soccer_tilemap + y * SOCCER_MAP_WIDTH,
                           SOCCER_MAP_WIDTH * sizeof(uint16_t)) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool soccer_pitch_setup(void)
{
    Cons32GfxBackground pitch = {0}, disabled = {0};
    pitch.control = 23;
    return gfx_scene_size(SCENE_WIDTH, SCENE_HEIGHT, 0) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK &&
           load_pitch() && gfx_scene_background(0, &pitch) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &disabled) == CONS32_DEVICE_OK &&
           soccer_pitch_show();
}

bool soccer_pitch_show(void)
{
    Cons32GfxComposition composition = {
        1, SCENE_X, SCENE_Y, {SCENE_X, SCENE_Y, SCENE_WIDTH, SCENE_HEIGHT}, SOCCER_VIEW_PITCH_KEY
    };
    return gfx_scene_compose(&composition) == CONS32_DEVICE_OK &&
           gfx_fill(SCENE_X, SCENE_Y, SCENE_WIDTH, SCENE_HEIGHT, SOCCER_VIEW_PITCH_KEY) ==
               CONS32_DEVICE_OK;
}

static bool sprite(uint32_t slot, int32_t x, int32_t y, uint32_t tile, uint32_t size)
{
    Cons32GfxSprite item = {0};
    item.x = x;
    item.y = y;
    item.pivot_x = (int32_t)(4 * size);
    item.pivot_y = item.pivot_x;
    item.tile = tile;
    item.width = size;
    item.height = size;
    item.flags = CONS32_GFX_SPRITE_ENABLE;
    return gfx_scene_sprite(slot, &item) == CONS32_DEVICE_OK;
}

static int32_t to_px(int32_t coordinate)
{
    return coordinate * 3 / (25 * SOCCER_UNIT);
}

static bool robot(const SoccerRobot *robot, uint32_t slot, uint32_t art)
{
    int32_t x = 136 + to_px(robot->position.x), y = 92 + to_px(robot->position.y);
    return sprite(slot, x + robot->heading.x / 16, y + robot->heading.y / 16, SOCCER_ART_NOSE, 1) &&
           sprite(2 + slot, x, y, art, 4);
}

bool soccer_pitch_draw(const SoccerMatch *match)
{
    uint32_t fence;
    return sprite(0, 136 + to_px(match->ball.x), 92 + to_px(match->ball.y), SOCCER_ART_BALL, 2) &&
           robot(&match->robot[0], 1, SOCCER_ART_MINT) &&
           robot(&match->robot[1], 2, SOCCER_ART_CORAL) &&
           gfx_scene_submit(&fence) == CONS32_DEVICE_OK &&
           gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
