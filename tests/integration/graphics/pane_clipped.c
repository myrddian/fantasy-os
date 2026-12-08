/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "pane.h"

/* The pane test's scrolls, clipped draws and text paths (spec/abi/libgfx-v2.md). */

/* Overlapping copies within the surface: rows 8 to 11 of columns 10 to 18 down by 2, in bands
 * of 2 rows from the bottom, then up by 1. */
int32_t pane_scrolls(void)
{
    uint8_t before[4][9];

    for (uint32_t row = 0; row < 4; ++row) {
        for (uint32_t x = 0; x < 9; ++x) {
            before[row][x] = AT(10 + x, 8 + row);
        }
    }
    uint8_t above = AT(10, 9);
    Cons32GfxBlit down = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 10, 8, 10, 10, 9, 4, 0};
    OK(gfx_blit(&down));
    for (uint32_t row = 0; row < 4; ++row) {
        for (uint32_t x = 0; x < 9; ++x) {
            CHECK(AT(10 + x, 10 + row) == before[row][x]);
        }
    }
    CHECK(AT(10, 9) == above);
    Cons32GfxBlit up = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 10, 10, 10, 9, 9, 4, 0};
    OK(gfx_blit(&up));
    for (uint32_t row = 0; row < 4; ++row) {
        for (uint32_t x = 0; x < 9; ++x) {
            CHECK(AT(10 + x, 9 + row) == before[row][x]);
        }
    }
    return 0;
}

/* The pixel of glyph text[i] at column x and row r of its cell: fg on a set bit, else bg. */
static uint32_t ink(const char *text, uint32_t i, uint32_t x, uint32_t r, uint32_t fg, uint32_t bg)
{
    uint32_t bits = CONS32_FONT_RAM[(uint32_t)(uint8_t)text[i] * 16 + r];
    return (bits >> (7u - x)) & 1u ? fg : bg;
}

/* Text through the step form, as the Lisp binding draws it. */
static int32_t stepped(int32_t x, int32_t y, const uint8_t *text, uint32_t length, uint32_t fg,
                       uint32_t bg)
{
    Cons32GfxProgress progress;
    Cons32DeviceStatus status = gfx_text_begin(x, y, length, fg, bg);

    while (status == CONS32_DEVICE_PENDING) {
        CHECK(gfx_progress(&progress) == CONS32_DEVICE_PENDING && progress.length == 1);
        status = gfx_step(text + progress.offset, progress.length, NULL);
    }
    OK(status);
    return 0;
}

/* Draws with negative coordinates and a narrow clip, and text on every path: an opaque copy
 * from the atlas, the step form at an odd column, XOR over it, and XOR opaque text that a clip
 * cuts at an odd column. */
int32_t pane_clipped(void)
{
    OK(gfx_fill(-3, -2, 6, 5, 30));
    OK(gfx_clip(32, 4, 8, 4));
    OK(gfx_line(20, 2, 50, 10, 31));
    OK(gfx_clip(0, 0, W, H));
    CHECK(AT(0, 0) == 30 && AT(2, 2) == 30 && AT(3, 0) != 30 && AT(0, 3) != 30);
    CHECK(AT(32, 5) == 31 && AT(36, 6) == 31 && AT(39, 7) == 31 && AT(31, 5) == 5 && AT(40, 7) == 5);

    OK(gfx_text(48, 12, (const uint8_t *)"Ab", 2, 3, 4));
    if (stepped(21, 14, (const uint8_t *)"Hi", 2, 6, 1) != 0) {
        return __LINE__;
    }
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_text(48, 12, (const uint8_t *)"Ab", 2, 15, CONS32_GFX_TRANSPARENT));
    OK(gfx_clip(24, 0, 8, H));
    OK(gfx_text(21, 14, (const uint8_t *)"Hi", 2, 0x10, 0x20));
    OK(gfx_clip(0, 0, W, H));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    for (uint32_t r = 0; r < 16; ++r) {
        for (uint32_t x = 0; x < 16; ++x) {
            uint32_t ab = ink("Ab", x / 8, x % 8, r, 3, 4) ^ ink("Ab", x / 8, x % 8, r, 15, 0);
            uint32_t hi = ink("Hi", x / 8, x % 8, r, 6, 1);
            if (21 + x >= 24 && 21 + x < 32) {
                hi ^= 0x20u ^ ink("Hi", x / 8, x % 8, r, 0x10, 0);
            }
            CHECK(AT(48 + x, 12 + r) == ab && AT(21 + x, 14 + r) == hi);
        }
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
