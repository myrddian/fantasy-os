/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sequencer-present-frame.h"

#include "video_internal.h"

static uint32_t color(uint32_t frame, uint32_t words, uint32_t index)
{
    uint32_t base = UINT32_C(0x103207) * index;
    uint32_t delta = index < words ? UINT32_C(0x010307) * frame : 0;
    return (base + delta) & UINT32_C(0xffffff);
}

void present_seed_scene(Bench *bench)
{
    for (uint32_t i = 0; i < COLORS; i++) {
        bench->devices[CONS32_SCENE_OFFSET + i] = (uint8_t)i;
    }
}

void present_prepare(Bench *bench, uint32_t frame, uint32_t words)
{
    static const uint32_t controls[PALETTE_WORD] = {
        1, 0, 0, 0x01e00280, 0, 0, 0, 0, 0, 0x01e00280,
    };
    for (uint32_t i = 0; i < PALETTE_WORD; i++) {
        le_write(bench->ram + DATA + 4 * i, controls[i]);
    }
    for (uint32_t i = 0; i < COLORS; i++) {
        le_write(bench->ram + DATA + 4 * (PALETTE_WORD + i), color(frame, words, i));
    }
}

uint32_t present_verify_pixels(Bench *bench, uint8_t *pixels, uint32_t frame, uint32_t words,
                               uint32_t hash)
{
    uint32_t width, height;
    assert(cons32_video_compose(bench->devices, pixels, CONS32_COMPOSE_MAX_BYTES, &width, &height));
    assert(width == 640 && height == 480);
    uint32_t tail = color(frame, words, 0);
    for (uint32_t i = 0; i < width * height; i++) {
        const uint8_t *rgb = pixels + 3 * i;
        uint32_t observed = (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | rgb[2];
        assert(observed == (i < COLORS ? color(frame, words, i) : tail));
        hash = (hash ^ observed) * UINT32_C(16777619);
    }
    return hash;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
