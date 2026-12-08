/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "copblit.h"

#include <cons32.h>
#include <cons32_gfx.h>
#include <stddef.h>

typedef struct SkyBand {
    uint32_t line;
    uint32_t rgb;
} SkyBand;

static const SkyBand sky[] = {
    {0, 0x16102e},   {36, 0x392c71},  {68, 0x245b9c},      {92, 0x1a9a91},
    {116, 0xcb665d}, {140, 0xf1a95f}, {SPLIT_Y, 0xf7ce91},
};

static const uint32_t faces[] = {
    0xff7d43, 0xf7c475, 0x526be0, 0x8e88ff, 0xe74472, 0xac427d, 0xa7fff2, 0x37b8b2,
};

static uint32_t blend_channel(uint32_t a, uint32_t b, uint32_t step, uint32_t span, uint32_t shift)
{
    a = (a >> shift) & 255u;
    b = (b >> shift) & 255u;
    return (a * (span - step) + b * step) / span;
}

static uint32_t blend(uint32_t a, uint32_t b, uint32_t step, uint32_t span)
{
    return (blend_channel(a, b, step, span, 16) << 16) | (blend_channel(a, b, step, span, 8) << 8) |
           blend_channel(a, b, step, span, 0);
}

static bool move(uint32_t line, uint32_t target, uint32_t value)
{
    return gfx_copper_move(line, target, value) == CONS32_DEVICE_OK;
}

static bool opening_colors(void)
{
    return move(0, CONS32_COPPER_PRESENT_CONTROL, 3) &&
           move(0, CONS32_COPPER_SCENE_RGB(1), 0x93f3f5) &&
           move(0, CONS32_COPPER_SCENE_RGB(2), 0x251b42) &&
           move(0, CONS32_COPPER_SCENE_RGB(3), 0xffe7a3) &&
           move(0, CONS32_COPPER_RASTER_RGB(LINE_INDEX), 0xfdc799) &&
           move(0, CONS32_COPPER_RASTER_RGB(SPARK_INDEX), 0xbbaddd);
}

static bool sky_bands(void)
{
    uint32_t band = 0;

    for (uint32_t line = 0; line < SPLIT_Y; line += 2) {
        while (line >= sky[band + 1].line) {
            band++;
        }
        const SkyBand *from = &sky[band];
        const SkyBand *to = &sky[band + 1];
        uint32_t rgb = blend(from->rgb, to->rgb, line - from->line, to->line - from->line);
        if (!move(line, CONS32_COPPER_RASTER_RGB(SKY_INDEX), rgb) ||
            !move(line, CONS32_COPPER_SCENE_RGB(0), rgb) ||
            (line == 82 && !move(line, CONS32_COPPER_SCENE_RGB(1), 0x55b5de)) ||
            (line == 94 && !move(line, CONS32_COPPER_SCENE_RGB(1), 0xc67bd9))) {
            return false;
        }
    }
    return true;
}

static bool stage_colors(void)
{
    if (!move(SPLIT_Y, CONS32_COPPER_PRESENT_CONTROL, 0) ||
        !move(SPLIT_Y, CONS32_COPPER_RASTER_RGB(0), 0x17122d) ||
        !move(SPLIT_Y, CONS32_COPPER_RASTER_RGB(SKY_INDEX), 0x301b47) ||
        !move(SPLIT_Y, CONS32_COPPER_RASTER_RGB(SHADOW_INDEX), 0x100d22)) {
        return false;
    }
    for (uint32_t i = 0; i < 8; i++) {
        uint32_t line = i < 4u ? SPLIT_Y : SPLIT_Y + 4u;
        if (!move(line, CONS32_COPPER_RASTER_RGB(FACE_INDEX + i), faces[i])) {
            return false;
        }
    }
    for (uint32_t line = SPLIT_Y + 8; line < RASTER_HEIGHT; line += 4) {
        uint32_t t = line - SPLIT_Y;
        uint32_t rgb = blend(0x301b47, 0x120d25, t, RASTER_HEIGHT - SPLIT_Y);
        if (!move(line, CONS32_COPPER_RASTER_RGB(SKY_INDEX), rgb) ||
            (line == SPLIT_Y + 8 && !move(line, CONS32_COPPER_RASTER_RGB(LINE_INDEX), 0x775282))) {
            return false;
        }
    }
    return true;
}

bool demo_setup_display(void)
{
    return gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY) == CONS32_DEVICE_OK &&
           opening_colors() && sky_bands() && stage_colors() &&
           gfx_copper_commit(NULL) == CONS32_DEVICE_OK;
}

bool demo_wobble(uint32_t frame)
{
    if (gfx_copper_begin(CONS32_GFX_COPPER_SCENE) != CONS32_DEVICE_OK) {
        return false;
    }
    for (uint32_t y = 0; y < LOGO_HEIGHT; y++) {
        int32_t offset = demo_sine(6 * y + 7 * frame) / 32;
        if (!move(y, CONS32_COPPER_BG0_SCROLL, (uint32_t)offset & 0xffffu)) {
            return false;
        }
    }
    return gfx_copper_commit(NULL) == CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
