/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GRAPHICS_DEMO_H
#define CONS32_GRAPHICS_DEMO_H

#include <cons32.h>

enum {
    DEMO_SCENERY_TILES = 52,
    DEMO_MAP_ENTRIES = 64 * 32,
    DEMO_SCENE_WIDTH = 320,
    DEMO_SCENE_HEIGHT = 240,
    DEMO_EMBLEM_BASE = 1024,
    DEMO_EMBLEM_TILES = 32,
    DEMO_EMBLEM_SIZE = DEMO_EMBLEM_TILES * 8,
    DEMO_EMBLEM_PIVOT = DEMO_EMBLEM_SIZE / 2,
};

typedef struct {
    volatile uint32_t *tiles;
    volatile uint16_t *map0;
    volatile uint16_t *map1;
    volatile uint32_t *palette;
} DemoScenery;

void demo_load_scenery(const DemoScenery *scenery);
void demo_load_emblem(volatile uint32_t *tiles, volatile uint32_t *palette);
void demo_sprite_matrix(uint32_t frame, int32_t matrix[4]);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
