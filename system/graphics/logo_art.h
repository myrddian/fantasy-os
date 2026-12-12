/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef LOGO_ART_H
#define LOGO_ART_H

#include "copblit.h"

#include <stdint.h>

#define LOGO_MAP_WIDTH 64u
#define LOGO_TILES_W (LOGO_WIDTH / 8)
#define LOGO_TILES_H (LOGO_HEIGHT / 8)
/* Tile 0 blank, then one 4-bit tile of 8 words for each map cell of the logo. */
#define LOGO_TILE_WORDS (8u * (1u + LOGO_TILES_W * LOGO_TILES_H))

void demo_logo_build(uint32_t *tiles, uint16_t *map);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
