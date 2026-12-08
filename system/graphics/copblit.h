/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef COPBLIT_H
#define COPBLIT_H

#include <stdbool.h>
#include <stdint.h>

#define RASTER_WIDTH 640
#define RASTER_HEIGHT 480
#define SPLIT_Y 152
#define SKY_INDEX 1u
#define LINE_INDEX 2u
#define SPARK_INDEX 3u
#define SHADOW_INDEX 4u
#define FACE_INDEX 16u

#define LOGO_WIDTH 264
#define LOGO_HEIGHT 64
#define LOGO_X 56
#define LOGO_Y 24

#define OBJECT_X 186
#define OBJECT_Y 174
#define OBJECT_WIDTH 268
#define OBJECT_HEIGHT 264

bool demo_setup_logo(void);
bool demo_setup_display(void);
bool demo_wobble(uint32_t frame);
int32_t demo_sine(uint32_t phase);
bool demo_fill(int32_t x, int32_t y, uint32_t width, uint32_t height, uint32_t color);
bool demo_draw_object(uint32_t frame);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
