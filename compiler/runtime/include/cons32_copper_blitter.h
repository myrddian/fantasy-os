/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COPPER_BLITTER_H
#define CONS32_COPPER_BLITTER_H

#include <stdint.h>

/* Copper lists and page publication (peripherals v5). */
#define CONS32_SCENE_COPPER ((__device uint32_t *)0xF005C094)
#define CONS32_SCENE_COPPER_STATUS ((const __device uint32_t *)0xF005C098)
#define CONS32_DISPLAY_COPPER ((__device uint32_t *)0xF005C09C)
#define CONS32_DISPLAY_COPPER_STATUS ((const __device uint32_t *)0xF005C0A0)
#define CONS32_RASTER_BUFFER_CONTROL ((__device uint32_t *)0xF005C0A4)
#define CONS32_RASTER_BUFFER_STATUS ((const __device uint32_t *)0xF005C0A8)
#define CONS32_RASTER_FLIP ((__device uint32_t *)0xF005C0AC)
#define CONS32_GRAPHICS_RELEASE ((__device uint32_t *)0xF005C0B0)
#define CONS32_RASTER_FLIPS_640 ((const __device uint32_t *)0xF005C0B4)
#define CONS32_RASTER_FLIPS_1024 ((const __device uint32_t *)0xF005C0B8)

#define CONS32_BUFFER_640 1u
#define CONS32_BUFFER_1024 2u
#define CONS32_BUFFER_PENDING(bits) ((uint32_t)(bits) << 8)
#define CONS32_COPPER_ENABLE 1u
#define CONS32_COPPER_BAD_LIST 0x100u
#define CONS32_SCENE_COPPER_BANK(bank) ((volatile uint32_t *)(0xF0254000u + 0x2000u * (bank)))
#define CONS32_DISPLAY_COPPER_BANK(bank) ((volatile uint32_t *)(0xF0258000u + 0x2000u * (bank)))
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

/* Graphics-memory transfers (peripherals v5). */
#define CONS32_BLIT_STATUS ((const __device uint32_t *)0xF005C0C0)
#define CONS32_BLIT_START ((__device uint32_t *)0xF005C0C4)
#define CONS32_BLIT_EDGES ((const __device uint32_t *)0xF005C0C8)
#define CONS32_BLIT_REMAINING ((const __device uint32_t *)0xF005C0CC)
#define CONS32_BLIT_SRC ((__device uint32_t *)0xF005C0D0)
#define CONS32_BLIT_DST ((__device uint32_t *)0xF005C0D4)
#define CONS32_BLIT_SRC_XY ((__device uint32_t *)0xF005C0D8)
#define CONS32_BLIT_DST_XY ((__device uint32_t *)0xF005C0DC)
#define CONS32_BLIT_SRC_STRIDE ((__device uint32_t *)0xF005C0E0)
#define CONS32_BLIT_DST_STRIDE ((__device uint32_t *)0xF005C0E4)
#define CONS32_BLIT_SIZE ((__device uint32_t *)0xF005C0E8)
#define CONS32_BLIT_COLOR ((__device uint32_t *)0xF005C0EC)
#define CONS32_BLIT_SCRATCH ((volatile uint8_t *)0xF0260000)

#define CONS32_BLIT_BUSY 1u
#define CONS32_BLIT_RESULT(status) (((uint32_t)(status) >> 4) & 15u)
#define CONS32_BLIT_COPY 1u
#define CONS32_BLIT_FILL 2u
#define CONS32_BLIT_COLOR_KEY 3u
#define CONS32_BLIT_EXPAND 4u
#define CONS32_BLIT_LINE 5u

/* Blitter v2 and the raster regions (peripherals v11). */
#define CONS32_BLIT_MODE ((__device uint32_t *)0xF005C100)
#define CONS32_BLIT_END_XY ((__device uint32_t *)0xF005C104)
#define CONS32_BLIT_QUEUE ((__device uint32_t *)0xF005C108)
#define CONS32_BLIT_QUEUE_CONTROL ((__device uint32_t *)0xF005C10C)
#define CONS32_BLIT_QUEUE_STATUS ((const __device uint32_t *)0xF005C110)
#define CONS32_REGION(i, j)                                                                        \
    ((__device uint32_t *)(0xF005C200u + 16u * (uint32_t)(i) + 4u * (uint32_t)(j)))

#define CONS32_BLIT_TRANSPARENT 0x10000u
#define CONS32_BLIT_BACKGROUND(index) ((uint32_t)(index) << 8)
#define CONS32_QUEUE_AT_VBLANK 1u
#define CONS32_QUEUE_RUNNING 1u
#define CONS32_QUEUE_RESULT(status) (((uint32_t)(status) >> 4) & 15u)
#define CONS32_QUEUE_COUNT(status) ((uint32_t)(status) >> 16)
#define CONS32_REGION_COUNT 16u

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
