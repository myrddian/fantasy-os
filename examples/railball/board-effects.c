/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "tiles.h"

#include <cons32_gfx.h>
#include <stdlib.h>

typedef struct {
    int camera_x, camera_y, slot;
} EffectSprites;

static bool stamp(EffectSprites *sprites, int x, int y, int tile, int bank, int priority,
                  uint32_t flips)
{
    const Cons32GfxSprite sprite = {
        x - sprites->camera_x, y - sprites->camera_y, 0, 0, tile, 1, 1,
        CONS32_GFX_SPRITE_ENABLE | flips, priority, bank, {0}, {0}
    };
    return gfx_scene_sprite(sprites->slot++, &sprite) == CONS32_DEVICE_OK;
}

static bool shake_panel(EffectSprites *sprites, const BoardImpact *hit, int age)
{
    /* Copy the wall and its adjoining ice together, tapering the deflection
       toward each end. Exposing BG0 again restores the exact original seam. */
    static const int shake[] = {2, 2, 1, -2, -2, -1, 1, 1, -1, -1};
    if (age >= (int)(sizeof(shake) / sizeof(shake[0]))) {
        return true;
    }
    int amplitude = abs(shake[age]) + (hit->speed >= SPRAY_SPEED && age < 5);
    for (int along = -2; along <= 2; along++) {
        int shift = amplitude - abs(along) / 2;
        if (shift == 0) {
            continue;
        }
        if (shake[age] < 0) {
            shift = -shift;
        }
        for (int depth = -1; depth <= 0; depth++) {
            int tx = hit->x / 8 + (hit->nx ? depth : along);
            int ty = hit->y / 8 + (hit->ny ? depth : along);
            if (tx < 0 || ty < 0 || tx >= ARENA_W / 8 || ty >= ARENA_H / 8) {
                continue;
            }
            uint16_t entry = arena_map_entry(tx, ty);
            uint32_t flips = (entry & 0x400 ? CONS32_GFX_SPRITE_HFLIP : 0) |
                             (entry & 0x800 ? CONS32_GFX_SPRITE_VFLIP : 0);
            if (!stamp(sprites, tx * 8 + hit->nx * shift, ty * 8 + hit->ny * shift,
                       entry & 0x3ff, entry >> 12, 2, flips)) {
                return false;
            }
        }
    }
    return true;
}

static bool spray_ice(EffectSprites *sprites, const BoardImpact *hit, int age)
{
    /* Tangential spread and inward speed (half pixels per tick), plus
       individual lifetimes. Lift peaks halfway through each chip's arc. */
    static const int chips[][3] = {
        {-5, 2, 13}, {-3, 4, 15}, {-2, 2, 10}, {0, 5, 14},
        {2, 3, 12}, {4, 4, 15}, {6, 2, 10}
    };
    for (int i = 0; i < (int)(sizeof(chips) / sizeof(chips[0])); i++) {
        int life = chips[i][2];
        if (age >= life) {
            continue;
        }
        int spread = chips[i][0] * (age + 2) / 2;
        int inward = 2 + chips[i][1] * age / 2;
        int lift = age * (life - age) / 7;
        int x = hit->x + hit->ny * spread - hit->nx * inward;
        int y = hit->y + hit->nx * spread - hit->ny * inward - lift;
        int tile = age + 4 >= life || i == 2 ? ICE_GRAIN : ICE_CHIP;
        if (!stamp(sprites, x - 4, y - 4, tile, 4, 0,
                   chips[i][0] < 0 ? CONS32_GFX_SPRITE_HFLIP : 0)) {
            return false;
        }
    }
    return true;
}

bool draw_board_impacts(const Match *match, int camera_x, int camera_y, int first_sprite)
{
    static int previous_count;
    EffectSprites sprites = {camera_x, camera_y, first_sprite};
    for (int i = 0; i < BOARD_IMPACTS; i++) {
        const BoardImpact *hit = &match->impacts[i];
        if (hit->remaining == 0) {
            continue;
        }
        int age = IMPACT_TICKS - hit->remaining;
        if (!shake_panel(&sprites, hit, age) ||
            (hit->speed >= SPRAY_SPEED && !spray_ice(&sprites, hit, age))) {
            return false;
        }
    }
    int count = sprites.slot - first_sprite;
    if (count < previous_count &&
        gfx_sprites_disable(sprites.slot, previous_count - count) != CONS32_DEVICE_OK) {
        return false;
    }
    previous_count = count;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
