/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TEST_LIBG2_IDENTITY_DRAWING_H
#define CONS32_TEST_LIBG2_IDENTITY_DRAWING_H

#include <stdint.h>

/* What the twins of identity_drawing (plan ruling N4, Task 7A) both draw: drawing_g1.c with the
 * LIBGFX calls in a buffered session on a V1 machine and drawing_g2.c as a draw list on a V2
 * machine, four checkpoints in each raster mode. Each checkpoint is a table of operations that
 * each twin turns into its own calls, after a fill of the page, so both draw the same by
 * construction. Coordinates fit the 640 x 480 page too; TWIN_PAGE as a size is the page's. */

enum { TWIN_CLIP = 1, TWIN_FILL, TWIN_COPY, TWIN_KEY, TWIN_EXPAND, TWIN_LINE };
enum { TWIN_NONE, TWIN_SPRITE, TWIN_BITS };

#define TWIN_PAGE 0x7FFF
#define TWIN_OPAQUE 0x10000u
#define TWIN_SPRITE_W 64u
#define TWIN_SPRITE_H 48u
#define TWIN_BITS_W 32u /* pixels; 4 bytes a row */
#define TWIN_BITS_H 16u
#define TWIN_BITS_BYTES (TWIN_BITS_W / 8u * TWIN_BITS_H)
#define TWIN_CHECKPOINTS 4u

typedef struct {
    uint8_t op, mode, source;
    int16_t x, y, w, h; /* a line's end point in w and h */
    uint32_t color; /* an expand's fg, bg in 15:8 and TWIN_OPAQUE */
    int16_t sx, sy;
} TwinOp;

typedef struct {
    uint32_t background;
    uint32_t count;
    const TwinOp *ops;
} TwinFrame;

/* A full-page fill; a fill the clip cuts on all four sides and one it cuts left and right; a
 * 300 x 200 outline of four fills in XOR and an XOR bar across it. */
static const TwinOp twin_fills[] = {
    {TWIN_CLIP, 0, 0, 100, 80, 200, 120, 0, 0, 0},
    {TWIN_FILL, 0, 0, 50, 40, 400, 300, 2u, 0, 0},
    {TWIN_FILL, 0, 0, -20, 90, 600, 5, 3u, 0, 0},
    {TWIN_CLIP, 0, 0, 0, 0, TWIN_PAGE, TWIN_PAGE, 0, 0, 0},
    {TWIN_FILL, 1, 0, 80, 60, 300, 1, 0x0Fu, 0, 0},
    {TWIN_FILL, 1, 0, 80, 259, 300, 1, 0x0Fu, 0, 0},
    {TWIN_FILL, 1, 0, 80, 61, 1, 198, 0x0Fu, 0, 0},
    {TWIN_FILL, 1, 0, 379, 61, 1, 198, 0x0Fu, 0, 0},
    {TWIN_FILL, 1, 0, 70, 150, 400, 10, 0xAAu, 0, 0},
};

/* Copies of the sprite: whole, with the source cut by its right and bottom edges, by its left
 * and top, under a clip, at the page's corner in 640; then keyed copies. */
static const TwinOp twin_copies[] = {
    {TWIN_COPY, 0, TWIN_SPRITE, 20, 20, 64, 48, 0, 0, 0},
    {TWIN_COPY, 0, TWIN_SPRITE, 120, 20, 64, 48, 0, 16, 8},
    {TWIN_COPY, 0, TWIN_SPRITE, 220, 20, 64, 48, 0, -10, -6},
    {TWIN_CLIP, 0, 0, 300, 30, 40, 30, 0, 0, 0},
    {TWIN_COPY, 0, TWIN_SPRITE, 290, 20, 64, 48, 0, 0, 0},
    {TWIN_CLIP, 0, 0, 0, 0, TWIN_PAGE, TWIN_PAGE, 0, 0, 0},
    {TWIN_COPY, 0, TWIN_SPRITE, 600, 440, 64, 48, 0, 0, 0},
    {TWIN_KEY, 0, TWIN_SPRITE, 20, 120, 64, 48, 0, 0, 0},
    {TWIN_KEY, 0, TWIN_SPRITE, 120, 120, 64, 48, 5u, 16, 8},
};

/* Expands clipped on the left by 3 pixels, opaque and transparent, one clipped from above and one
 * unclipped; the eight octants of a line about (450, 300), a line the clip cuts and one wholly
 * outside the clip. */
static const TwinOp twin_expands_lines[] = {
    {TWIN_EXPAND, 0, TWIN_BITS, 20, 20, 32, 16, 0x0Fu | 0x77u << 8 | TWIN_OPAQUE, 0, 0},
    {TWIN_CLIP, 0, 0, 103, 50, 200, 100, 0, 0, 0},
    {TWIN_EXPAND, 0, TWIN_BITS, 100, 60, 32, 16, 0x0Fu | 0x77u << 8 | TWIN_OPAQUE, 0, 0},
    {TWIN_EXPAND, 0, TWIN_BITS, 100, 90, 32, 16, 0xF0u, 0, 0},
    {TWIN_CLIP, 0, 0, 0, 200, 300, 100, 0, 0, 0},
    {TWIN_EXPAND, 0, TWIN_BITS, 20, 195, 32, 16, 0x3Cu | 0x11u << 8 | TWIN_OPAQUE, 0, 0},
    {TWIN_LINE, 0, 0, 10, 10, 100, 20, 0x3Cu, 0, 0},
    {TWIN_CLIP, 0, 0, 0, 0, TWIN_PAGE, TWIN_PAGE, 0, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 550, 330, 1u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 480, 400, 2u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 420, 400, 3u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 350, 330, 4u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 350, 270, 5u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 420, 200, 6u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 480, 200, 7u, 0, 0},
    {TWIN_LINE, 0, 0, 450, 300, 550, 270, 8u, 0, 0},
    {TWIN_CLIP, 0, 0, 400, 50, 100, 60, 0, 0, 0},
    {TWIN_LINE, 0, 0, 380, 40, 520, 130, 9u, 0, 0},
    {TWIN_CLIP, 0, 0, 0, 0, TWIN_PAGE, TWIN_PAGE, 0, 0, 0},
};

/* Each logic mode, replace, XOR, AND and OR, for a fill and for a copy over it. */
static const TwinOp twin_logic[] = {
    {TWIN_FILL, 0, 0, 20, 20, 60, 60, 0x3Cu, 0, 0},
    {TWIN_COPY, 0, TWIN_SPRITE, 40, 40, 64, 48, 0, 0, 0},
    {TWIN_FILL, 1, 0, 130, 20, 60, 60, 0x3Cu, 0, 0},
    {TWIN_COPY, 1, TWIN_SPRITE, 150, 40, 64, 48, 0, 0, 0},
    {TWIN_FILL, 2, 0, 240, 20, 60, 60, 0x3Cu, 0, 0},
    {TWIN_COPY, 2, TWIN_SPRITE, 260, 40, 64, 48, 0, 0, 0},
    {TWIN_FILL, 3, 0, 350, 20, 60, 60, 0x3Cu, 0, 0},
    {TWIN_COPY, 3, TWIN_SPRITE, 370, 40, 64, 48, 0, 0, 0},
};

#define TWIN_COUNT(table) (uint32_t)(sizeof(table) / sizeof(table[0]))

static const TwinFrame twin_frames[TWIN_CHECKPOINTS] = {
    {0x21u, TWIN_COUNT(twin_fills), twin_fills},
    {0x30u, TWIN_COUNT(twin_copies), twin_copies},
    {0x40u, TWIN_COUNT(twin_expands_lines), twin_expands_lines},
    {0x55u, TWIN_COUNT(twin_logic), twin_logic},
};

static uint32_t twin_palette[256];
static uint8_t twin_sprite[TWIN_SPRITE_W * TWIN_SPRITE_H];
static uint8_t twin_bits[TWIN_BITS_BYTES];

/* Every entry its own colour; a sprite with zeros and fives in it for the keys; bits with set
 * and clear runs. */
static void twin_data(void)
{
    for (uint32_t i = 0; i < 256u; i++) {
        twin_palette[i] = ((i * 0x030507u) ^ 0x204060u) & 0xFFFFFFu;
    }
    for (uint32_t y = 0; y < TWIN_SPRITE_H; y++) {
        for (uint32_t x = 0; x < TWIN_SPRITE_W; x++) {
            twin_sprite[y * TWIN_SPRITE_W + x] = (uint8_t)((x * 3u + y * 7u) % 29u +
                                                           ((x / 8u) & 1u) * 100u);
        }
    }
    for (uint32_t i = 0; i < TWIN_BITS_BYTES; i++) {
        twin_bits[i] = (uint8_t)((i * 37u) ^ 0xA5u);
    }
}

/* A size of TWIN_PAGE is the page's. */
static int32_t twin_size(int16_t size, int32_t page)
{
    return size == TWIN_PAGE ? page : size;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
