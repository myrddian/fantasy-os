/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"
#include "logo_art.h"

#include <cons32.h>
#include <cons32_gfx.h>

static uint32_t logo_tiles[LOGO_TILE_WORDS];
static uint16_t logo_map[LOGO_MAP_WIDTH * LOGO_TILES_H];

bool demo_setup_logo(void)
{
    Cons32GfxBackground logo = {CONS32_BG_CTRL(1, 0, 1, 0, 0, 0, 0), 0, 0, {0, 0, 0, 0}, 0, 0};
    Cons32GfxBackground disabled = {0, 0, 0, {0, 0, 0, 0}, 0, 0};
    demo_logo_build(logo_tiles, logo_map);
    return gfx_scene_size(LOGO_WIDTH, LOGO_HEIGHT, 0) == CONS32_DEVICE_OK &&
           gfx_scene_background(0, &logo) == CONS32_DEVICE_OK &&
           gfx_scene_background(1, &disabled) == CONS32_DEVICE_OK &&
           gfx_sprites_disable(0, 128) == CONS32_DEVICE_OK &&
           gfx_tile_upload(0, (const uint8_t *)logo_tiles, sizeof(logo_tiles)) == CONS32_DEVICE_OK &&
           gfx_map_upload(0, 0, logo_map, sizeof(logo_map)) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
