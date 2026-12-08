/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_BLIT_TEST_H
#define CONS32_VIDEO_BLIT_TEST_H

#include "video_test.h"

#include <assert.h>

#define BUS_FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)

#define REG_STATUS UINT32_C(0xf005c000)
#define REG_SUBMIT UINT32_C(0xf005c004)
#define REG_FRAME UINT32_C(0xf005c008)
#define REG_RASTER UINT32_C(0xf005c010)
#define REG_SCENE_COPPER UINT32_C(0xf005c094)
#define REG_DISPLAY_COPPER UINT32_C(0xf005c09c)
#define REG_BUFFER_CONTROL UINT32_C(0xf005c0a4)
#define REG_BUFFER_STATUS UINT32_C(0xf005c0a8)
#define REG_FLIP UINT32_C(0xf005c0ac)
#define REG_RELEASE UINT32_C(0xf005c0b0)
#define REG_FLIPS_640 UINT32_C(0xf005c0b4)
#define REG_FLIPS_1024 UINT32_C(0xf005c0b8)
#define REG_BLIT_STATUS UINT32_C(0xf005c0c0)
#define REG_BLIT_START UINT32_C(0xf005c0c4)
#define REG_BLIT_EDGES UINT32_C(0xf005c0c8)
#define REG_BLIT_REMAINING UINT32_C(0xf005c0cc)
#define REG_BLIT_SRC UINT32_C(0xf005c0d0)
#define REG_BLIT_DST UINT32_C(0xf005c0d4)
#define REG_BLIT_SRC_XY UINT32_C(0xf005c0d8)
#define REG_BLIT_DST_XY UINT32_C(0xf005c0dc)
#define REG_BLIT_SRC_STRIDE UINT32_C(0xf005c0e0)
#define REG_BLIT_DST_STRIDE UINT32_C(0xf005c0e4)
#define REG_BLIT_SIZE UINT32_C(0xf005c0e8)
#define REG_BLIT_COLOR UINT32_C(0xf005c0ec)

#define FB_640 UINT32_C(0xf0000000)
#define FB_1024 UINT32_C(0xf0100000)
#define TILE UINT32_C(0xf0200000)
#define MAP0 UINT32_C(0xf0240000)
#define MAP1 UINT32_C(0xf0248000)
#define SCRATCH UINT32_C(0xf0260000)
#define FIRST_VBLANK UINT32_C(266667)

static inline void write_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vwrite(state, address, value) == CONS32_BUS_READY);
}

static inline void expect_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(vread(state, address) == (CONS32_BUS_READY | value));
}

static inline void tick(uint8_t *state, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        cons32_devices_tick(state);
    }
}

static inline void set_blit_source(uint8_t *state, uint32_t base, uint32_t xy, uint32_t stride)
{
    write_word(state, REG_BLIT_SRC, base);
    write_word(state, REG_BLIT_SRC_XY, xy);
    write_word(state, REG_BLIT_SRC_STRIDE, stride);
}

static inline void set_blit_destination(uint8_t *state, uint32_t base, uint32_t xy, uint32_t stride)
{
    write_word(state, REG_BLIT_DST, base);
    write_word(state, REG_BLIT_DST_XY, xy);
    write_word(state, REG_BLIT_DST_STRIDE, stride);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
