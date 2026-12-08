/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef RAILBALL_TILES_H
#define RAILBALL_TILES_H

#include "railball.h"

enum ArenaTile {
    FLOOR_A, FLOOR_B, MIDFIELD, RAIL, VOLT_NET, CINDER_NET, METAL, MARKING, RIVET, ORBIT,
    PUCK, SPARK, CURSOR, ICE_CHIP, ICE_GRAIN, COUNT_ONE_TILE, COUNT_TWO_TILE, COUNT_THREE_TILE, SKATER,
    SKATER_W = 3, SKATER_H = 4, SKATER_TILES = SKATER_W * SKATER_H,
    FALL_TILE = SKATER + SKATE_VIEWS * SKATE_POSES * SKATER_TILES,
    FALL_W = 4, FALL_TILES = FALL_W * SKATER_H, FALL_FRAMES = 8
};

uint16_t arena_map_entry(int x, int y);
bool draw_board_impacts(const Match *match, int camera_x, int camera_y, int first_sprite);
bool arena_load_tiles(void);
bool arena_scroll(int x, int y);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
