/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX_VALUES_H
#define CONS32_GFX_VALUES_H

#include <stdint.h>

/* The values a program passes to a graphics library (Stage 8 ruling K19): packed coordinates,
 * the scene control words and the Copper's move words and target codes. cons32.h,
 * cons32_copper_blitter.h, cons32_gfx.h and cons32_g2.h include this header, so a program needs
 * no device header for them. */

/* Sizes are counts (sprites in tiles). BG sizes are map dimension codes. */
#define CONS32_PACK_XY(x, y) (((uint32_t)(x) & 0xFFFFu) | ((uint32_t)(y) << 16))
#define CONS32_SPRITE_SIZE(base, w, h)                                                              \
    (((uint32_t)(base) & 0x1FFFu) | ((((uint32_t)(w) - 1u) & 0x3Fu) << 16) |                         \
     ((((uint32_t)(h) - 1u) & 0x3Fu) << 24))
#define CONS32_SPRITE_CTRL(enable, affine, hflip, vflip, priority, bank)                             \
    (((uint32_t)(enable) & 1u) | (((uint32_t)(affine) & 1u) << 1) |                                   \
     (((uint32_t)(hflip) & 1u) << 2) | (((uint32_t)(vflip) & 1u) << 3) |                              \
     (((uint32_t)(priority) & 3u) << 4) | (((uint32_t)(bank) & 15u) << 8))
#define CONS32_BG_CTRL(enable, priority, wcode, hcode, block, affine, wrap)                          \
    (((uint32_t)(enable) & 1u) | (((uint32_t)(priority) & 3u) << 1) |                                \
     (((uint32_t)(wcode) & 3u) << 4) | (((uint32_t)(hcode) & 3u) << 6) |                              \
     (((uint32_t)(block) & 7u) << 8) | (((uint32_t)(affine) & 1u) << 12) |                            \
     (((uint32_t)(wrap) & 1u) << 13))

/* A Copper move (peripherals v5): the first word of the entry, the value is the second. */
#define CONS32_COPPER_MOVE(line, target)                                                           \
    (0x80000000u | ((uint32_t)(target) << 10) | (uint32_t)(line))

#define CONS32_COPPER_BACKDROP 0x000u
#define CONS32_COPPER_BG0_SCROLL 0x001u
#define CONS32_COPPER_BG1_SCROLL 0x002u
#define CONS32_COPPER_BG1_PA 0x003u
#define CONS32_COPPER_BG1_PB 0x004u
#define CONS32_COPPER_BG1_PC 0x005u
#define CONS32_COPPER_BG1_PD 0x006u
#define CONS32_COPPER_BG1_REF_X 0x007u
#define CONS32_COPPER_BG1_REF_Y 0x008u

#define CONS32_COPPER_PRESENT_CONTROL 0x000u
#define CONS32_COPPER_PRESENT_ORIGIN 0x001u
#define CONS32_COPPER_PRESENT_CLIP_ORIGIN 0x002u
#define CONS32_COPPER_PRESENT_CLIP_SIZE 0x003u
#define CONS32_COPPER_PRESENT_KEY 0x004u
/* Display targets of peripherals v11: the glyph registers and region i, word j. */
#define CONS32_COPPER_GLYPH_CONTROL 0x005u
#define CONS32_COPPER_GLYPH_FONT 0x006u
#define CONS32_COPPER_GLYPH_ORIGIN 0x007u
#define CONS32_COPPER_REGION(i, j) (0x040u + 4u * (uint32_t)(i) + (uint32_t)(j))
#define CONS32_COPPER_RASTER_RGB(index) (0x100u + (uint32_t)(index))
#define CONS32_COPPER_SCENE_RGB(index) (0x200u + (uint32_t)(index))

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
