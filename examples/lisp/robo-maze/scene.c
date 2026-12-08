/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "factory-art.h"
#include "view.h"
#include <cons32_gfx.h>
#include <kernel.h>
#include <string.h>

bool rm_scene_open(void)
{
    Cons32GfxBackground factory = {0}, off = {0};
    factory.control = 1u | (3u << 1) | (2u << 4) | (1u << 6);
    Cons32GfxComposition window = {1, BAY_X, BAY_Y, {BAY_X, BAY_Y, 640, 480}, BAY_KEY};
    for (uint32_t i = 0; i < 16; i++) {
        if (gfx_scene_palette_set(i, palette[i]) != CONS32_DEVICE_OK ||
            gfx_scene_palette_set(16u + i, palette[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (uint32_t at = 0; at < sizeof(pixels); at += 512u) {
        uint32_t bytes = sizeof(pixels) - at;
        if (gfx_tile_upload(at / 32u, pixels + at, bytes < 512u ? bytes : 512u) !=
            CONS32_DEVICE_OK) {
            return false;
        }
    }
    return gfx_scene_size(640, 480, 0) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK &&
           gfx_scene_background(0, &factory) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &off) == CONS32_DEVICE_OK &&
           gfx_scene_compose(&window) == CONS32_DEVICE_OK;
}

static int32_t relay_cell, lift_cell;

bool rm_scene_board(const uint8_t *board)
{
    relay_cell = -1;
    lift_cell = -1;
    uint32_t aligned[40];
    uint16_t *row = (uint16_t *)aligned;
    for (int y = 0; y < 60; y++) {
        for (int x = 0; x < 80; x++) {
            int cell = (y / 4) * FLOOR_W + x / 4;
            int tile = board[cell];
            row[x] = (uint16_t)(16 * tile + 4 * (y % 4) + x % 4);
            if (tile >= NORTH_BELT && tile <= WEST_BELT) {
                row[x] |= 1u << 12;
            }
            if (tile == RELAY) {
                relay_cell = cell;
            } else if (tile == LIFT) {
                lift_cell = cell;
            }
        }
        if (gfx_map_upload(0, (uint32_t)y * 128u, row, sizeof(aligned)) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return relay_cell >= 0 && lift_cell >= 0;
}

static bool sprite(int slot, int x, int y, int tile, int extent)
{
    Cons32GfxSprite item = {0};
    item.x = x;
    item.y = y;
    item.pivot_x = extent * 4;
    item.pivot_y = extent * 4;
    item.tile = (uint32_t)tile;
    item.width = (uint32_t)extent;
    item.height = (uint32_t)extent;
    item.flags = CONS32_GFX_SPRITE_ENABLE;
    return gfx_scene_sprite((uint32_t)slot, &item) == CONS32_DEVICE_OK;
}

static uint32_t parked_cell, phase_shown;
static int rover_art;

static bool machinery(uint32_t phase)
{
    static const uint32_t glow[] = {
        0x72e7c2, 0x65d6b3, 0x56bfa0, 0x48a78e, 0x40947f, 0x48a78e, 0x56bfa0, 0x65d6b3,
    };
    return gfx_scene_palette_set(16 + 7, glow[phase % 8]) == CONS32_DEVICE_OK &&
           gfx_tile_upload(16 * GEAR, rotor_frames + (phase % 16) * 512u, 512) == CONS32_DEVICE_OK;
}

bool rm_scene_idle(void)
{
    static const int bob[] = {0, -1, -2, -2, -1, 0, 1, 1};
    uint32_t phase = TimeMs() / 140u;
    if (phase == phase_shown) {
        return true;
    }
    phase_shown = phase;
    int art = rover_art + (phase % 24 == 0 ? 16 : 0);
    uint32_t fence;
    return machinery(phase) &&
           sprite(0, (int)(parked_cell % FLOOR_W) * 32 + 16,
                  (int)(parked_cell / FLOOR_W) * 32 + 16 + bob[phase % 8], art, 4) &&
           gfx_scene_submit(&fence) == CONS32_DEVICE_OK &&
           gfx_scene_wait(fence) == CONS32_DEVICE_OK;
}

static bool slide(uint32_t from, uint32_t to, int art)
{
    int x = (int)(from % FLOOR_W) * 32 + 16;
    int y = (int)(from / FLOOR_W) * 32 + 16;
    int dx = (int)(to % FLOOR_W) * 32 + 16 - x;
    int dy = (int)(to / FLOOR_W) * 32 + 16 - y;
    int frames = from == to ? 1 : 4;
    for (int i = 1; i <= frames; i++) {
        uint32_t fence;
        if (!sprite(0, x + dx * i / frames, y + dy * i / frames, art, 4) ||
            gfx_scene_submit(&fence) != CONS32_DEVICE_OK ||
            gfx_scene_wait(fence) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

bool rm_scene_draw(const FactoryView *view, uint32_t previous)
{
    static const int step[] = {-FLOOR_W, 1, FLOOR_W, -1};
    int goal = view->target == 1 ? relay_cell : lift_cell;
    int art = view->facing == 0 ? 160 : 208 + 32 * ((int)view->facing - 1);
    parked_cell = view->cell;
    rover_art = art;
    uint32_t phase = TimeMs() / 140u;
    if (phase != phase_shown && !machinery(phase)) {
        return false;
    }
    phase_shown = phase;
    if (view->turns % 7 == 4) {
        art += 16;
    }
    if (!sprite(1, goal % FLOOR_W * 32 + 16, goal / FLOOR_W * 32 + 15, 192, 4)) {
        return false;
    }
    if (view->event == 5 || view->event == 7) {
        previous = view->cell;
    } else if (view->event == 3 && previous != view->cell) {
        int delta = step[view->facing];
        int via = (int)previous;
        if (strcmp(view->action, "FORWARD") == 0) {
            via += delta;
        } else if (strcmp(view->action, "BACK") == 0) {
            via -= delta;
        }
        if (via >= 0 && via < FLOOR_CELLS && view->board[via] != WALL &&
            (uint32_t)via != previous && (uint32_t)via != view->cell) {
            if (!slide(previous, (uint32_t)via, art)) {
                return false;
            }
            previous = (uint32_t)via;
        }
    }
    return slide(previous, view->cell, art);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
