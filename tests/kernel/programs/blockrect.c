/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_block.h>
#include <kernel.h>
#include <stddef.h>

/* The rectangle operations through cons32_block.h (ADR 0029), run as a program under the kernel so
 * timer interrupts land inside the transfers. A 64 x 48 sprite is drawn onto a 320 x 200 surface
 * with a transparent key, then copied and filled on the word and byte paths. Each result is
 * compared with a byte loop over a second surface. Prints the passing line and exits 86, or
 * prints the failing check's line and exits 1. */

#define SPRITE_W 64u
#define SPRITE_H 48u
#define SURFACE_W 320u
#define SURFACE_H 200u
#define KEY 0x00u

#define CHECK(test) do { \
    if (!(test)) { \
        Print("block rect check %d\n", __LINE__); \
        return 1; \
    } \
} while (0)

static uint8_t sprite[SPRITE_W * SPRITE_H];
static uint8_t surface[SURFACE_W * SURFACE_H];
static uint8_t expected[SURFACE_W * SURFACE_H];

/* Every fifth sprite byte is the key, so the keyed copy leaves those surface bytes alone. */
static void draw_sprite(void)
{
    for (uint32_t i = 0; i < SPRITE_W * SPRITE_H; i++) {
        sprite[i] = i % 5u == 0 ? KEY : (uint8_t)(i * 7u + 1u);
        if (sprite[i] == KEY && i % 5u != 0) {
            sprite[i] = 0x80u;
        }
    }
}

static void paint_surfaces(void)
{
    for (uint32_t i = 0; i < SURFACE_W * SURFACE_H; i++) {
        surface[i] = (uint8_t)(i * 13u + 5u);
        expected[i] = surface[i];
    }
}

static void reference_copy(uint32_t x, uint32_t y, uint32_t width, uint32_t rows, int keyed)
{
    for (uint32_t r = 0; r < rows; r++) {
        for (uint32_t c = 0; c < width; c++) {
            uint8_t b = sprite[r * SPRITE_W + c];

            if (!keyed || b != KEY) {
                expected[(y + r) * SURFACE_W + x + c] = b;
            }
        }
    }
}

static void reference_fill(uint32_t x, uint32_t y, uint32_t width, uint32_t rows, uint8_t value)
{
    for (uint32_t r = 0; r < rows; r++) {
        for (uint32_t c = 0; c < width; c++) {
            expected[(y + r) * SURFACE_W + x + c] = value;
        }
    }
}

static int same_surfaces(void)
{
    for (uint32_t i = 0; i < SURFACE_W * SURFACE_H; i++) {
        if (surface[i] != expected[i]) {
            Print("byte %u is %u, expected %u\n", i, surface[i], expected[i]);
            return 0;
        }
    }
    return 1;
}

static uint8_t *at(uint32_t x, uint32_t y)
{
    return surface + y * SURFACE_W + x;
}

static int check_layout(void)
{
    Cons32Rect r;

    CHECK(sizeof(Cons32Rect) == 32u);
    CHECK(offsetof(Cons32Rect, dst) == 0u && offsetof(Cons32Rect, src) == 4u);
    CHECK(offsetof(Cons32Rect, dst_stride) == 8u && offsetof(Cons32Rect, src_stride) == 12u);
    CHECK(offsetof(Cons32Rect, width) == 16u && offsetof(Cons32Rect, rows) == 20u);
    CHECK(offsetof(Cons32Rect, done) == 24u && offsetof(Cons32Rect, key) == 28u);
    r.done = 9u;
    r.key = 0x5Au;
    cons32_rect_set(&r, surface, sprite, SURFACE_W, SPRITE_W, 3u, 4u);
    CHECK(r.dst == (uint32_t)surface && r.src == (uint32_t)sprite);
    CHECK(r.dst_stride == SURFACE_W && r.src_stride == SPRITE_W);
    CHECK(r.width == 3u && r.rows == 4u && r.done == 0u && r.key == 0x5Au);
    return 0;
}

/* The brief's case: the whole sprite, keyed, at an odd column. */
static int check_keyed_sprite(void)
{
    Cons32Rect r;

    cons32_rect_set(&r, at(37u, 21u), sprite, SURFACE_W, SPRITE_W, SPRITE_W, SPRITE_H);
    r.key = KEY;
    CHECK(cons32_copy_rect_key(&r) == 0);
    reference_copy(37u, 21u, SPRITE_W, SPRITE_H, 1);
    CHECK(same_surfaces());
    return 0;
}

static int check_copies(void)
{
    Cons32Rect r;

    cons32_rect_set(&r, at(100u, 120u), sprite, SURFACE_W, SPRITE_W, SPRITE_W, SPRITE_H);
    CHECK(cons32_copy_rect(&r) == 0);
    reference_copy(100u, 120u, SPRITE_W, SPRITE_H, 0);
    CHECK(same_surfaces());
    cons32_rect_set(&r, at(201u, 3u), sprite, SURFACE_W, SPRITE_W, 17u, 9u);
    CHECK(cons32_copy_rect(&r) == 0);
    reference_copy(201u, 3u, 17u, 9u, 0);
    CHECK(same_surfaces());
    return 0;
}

static int check_fills(void)
{
    Cons32Rect r;

    cons32_rect_set(&r, at(0u, 180u), NULL, SURFACE_W, 0u, SURFACE_W, 20u);
    r.src = 0x1234A7u; /* only bits 7:0 are the value */
    CHECK(cons32_fill_rect(&r) == 0);
    reference_fill(0u, 180u, SURFACE_W, 20u, 0xA7u);
    CHECK(same_surfaces());
    cons32_rect_set(&r, at(9u, 77u), NULL, SURFACE_W, 0u, 5u, 31u);
    r.src = 0x3Cu;
    CHECK(cons32_fill_rect(&r) == 0);
    reference_fill(9u, 77u, 5u, 31u, 0x3Cu);
    CHECK(same_surfaces());
    return 0;
}

/* A zero width or zero rows writes nothing and returns 0. */
static int check_empty(void)
{
    Cons32Rect r;

    cons32_rect_set(&r, at(1u, 1u), sprite, SURFACE_W, SPRITE_W, 0u, 7u);
    CHECK(cons32_copy_rect(&r) == 0 && cons32_fill_rect(&r) == 0);
    cons32_rect_set(&r, at(1u, 1u), sprite, SURFACE_W, SPRITE_W, 7u, 0u);
    r.key = 1u;
    CHECK(cons32_copy_rect_key(&r) == 0);
    CHECK(same_surfaces());
    return 0;
}

int main(void)
{
    draw_sprite();
    paint_surfaces();
    if (check_layout() || check_keyed_sprite() || check_copies() || check_fills() ||
        check_empty()) {
        return 1;
    }
    Print("block rect passed\n");
    return 86;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
