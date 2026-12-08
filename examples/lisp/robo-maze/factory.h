/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_FACTORY_H
#define ROBO_MAZE_FACTORY_H

#include <stdint.h>

#define FLOOR_W 20
#define FLOOR_H 15
#define FLOOR_CELLS (FLOOR_W * FLOOR_H)

enum Terrain { DECK, WALL, PIT, GEAR, NORTH_BELT, EAST_BELT, SOUTH_BELT, WEST_BELT, RELAY, LIFT };

const char *factory_name(uint32_t floor);
void factory_generate(uint8_t *board, uint32_t seed, uint32_t floor);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
