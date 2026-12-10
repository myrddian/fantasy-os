/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "pane.h"

/* The LIBGFX pane backend (spec/abi/libgfx-v2.md), for libgfx_pane.sh. Run from SHELL on the
 * system console, the program makes a 64 x 32 pixel console and starts a thread on it. The
 * thread opens a pane session and draws, and it checks the surface bytes through the pointer
 * that the parent, the console's owner, got from ConSurface. After each of its three presents
 * the parent takes the console's damage. The program prints a line for each part, then exits. */

uint8_t *surface;
static volatile int32_t child_result = -1;
static volatile int32_t phase;
static volatile uint32_t fences[3];

static const uint8_t picture[32] = {
    11, 0, 12, 13, 14, 15, 16, 17,
    21, 22, 0, 24, 25, 26, 27, 28,
    31, 32, 33, 0, 35, 36, 37, 38,
    41, 42, 43, 44, 0, 46, 47, 48,
};
static const uint8_t stencil[2] = {0x80u, 0x01u};
static const Cons32GfxGlyphs glyphs_off = {0, 0, 0, 0, 0};
static const Cons32GfxBand band = {0, 256, 0, 0, 0, 1, 1};
static const Cons32GfxRegion region = {0, 0, 0, 0, 0, 0, 0, 0};
static const uint32_t cell = 0;

/* The hardware's calls, which a pane session refuses. */
static int32_t refusals(void)
{
    uint32_t fence = 0;
    Cons32GfxCaps caps;
    Cons32GfxFrame frame;

    REFUSED(gfx_caps(&caps));
    REFUSED(gfx_frame_wait(0, CONS32_GFX_FRAME_STARTED, 0));
    REFUSED(gfx_frame_status(&frame));
    REFUSED(gfx_scene_submit(&fence));
    REFUSED(gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY));
    REFUSED(gfx_buffered_bands(&band, 1));
    REFUSED(gfx_glyphs(&glyphs_off));
    REFUSED(gfx_glyph_cells(0, 0, &cell, 1));
    REFUSED(gfx_glyph_rows(0, 0, &cell, 1, 1, 1));
    REFUSED(gfx_glyph_move(0, 0, 0, 1, 1, 1));
    REFUSED(gfx_queue_begin());
    REFUSED(gfx_region_set(0, &region));
    REFUSED(gfx_reveal());
    REFUSED(gfx_raster_copy(0, 0, (const uint8_t *)&cell, 4, 4, 1));
    return 0;
}

/* The fill, a pixel, the line, the glyph A from Font RAM, then XOR. */
static int32_t drawing(void)
{
    OK(gfx_fill(0, 0, W, H, 5));
    OK(gfx_pixel(3, 4, 9));
    OK(gfx_line(0, 0, 63, 31, 7));
    OK(gfx_text(0, 16, (const uint8_t *)"A", 1, 2, CONS32_GFX_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_fill(40, 2, 4, 2, 3));
    OK(gfx_rect(44, 6, 6, 4, 1));
    OK(gfx_rect(44, 6, 6, 4, 1));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));

    CHECK(AT(63, 0) == 5 && AT(30, 31) == 5 && AT(3, 4) == 9);
    CHECK(AT(0, 0) == 7 && AT(63, 31) == 7 && AT(61, 30) == 7 && AT(62, 31) == 7);
    for (uint32_t row = 0; row < 16; ++row) {
        uint32_t bits = CONS32_FONT_RAM['A' * 16 + row];
        for (uint32_t x = 0; x < 8; ++x) {
            CHECK(AT(x, 16 + row) == ((bits >> (7u - x)) & 1u ? 2 : 5));
        }
    }
    CHECK(AT(40, 2) == 6 && AT(43, 3) == 6 && AT(44, 2) == 5);
    CHECK(AT(44, 6) == 5 && AT(49, 9) == 5 && AT(44, 8) == 5 && AT(47, 7) == 5);
    return 0;
}

/* Bitmaps in the heap: a copy, an overlapping copy on the surface, a keyed copy that the
 * surface's corner clips, and a 1-bit expand on the CPU. */
static int32_t bitmaps(void)
{
    uint32_t image = 0;
    uint32_t bits = 0;
    uint8_t below[4];
    uint8_t past[4];

    OK(gfx_bitmap_alloc(8, 4, &image));
    OK(gfx_bitmap_upload(image, picture, sizeof picture, 8));
    Cons32GfxBlit copy = {image, CONS32_GFX_RASTER, 0, 0, 10, 8, 8, 4, 0};
    OK(gfx_blit(&copy));
    Cons32GfxBlit shift = {CONS32_GFX_RASTER, CONS32_GFX_RASTER, 10, 8, 11, 8, 8, 4, 0};
    OK(gfx_blit(&shift));
    for (uint32_t i = 0; i < 4; ++i) {
        below[i] = AT(i, 31);
        past[i] = surface[W * H + i];
    }
    Cons32GfxBlit keyed = {image, CONS32_GFX_RASTER, 0, 0, 60, 30, 8, 4, 0};
    OK(gfx_blit_key(&keyed));
    OK(gfx_bitmap_alloc(1, 2, &bits));
    OK(gfx_bitmap_upload(bits, stencil, sizeof stencil, 1));
    OK(gfx_expand(20, 20, bits, 8, 2, 13, CONS32_GFX_TRANSPARENT));

    for (uint32_t row = 0; row < 4; ++row) {
        CHECK(AT(10, 8 + row) == picture[row * 8]);
        for (uint32_t x = 0; x < 8; ++x) {
            CHECK(AT(11 + x, 8 + row) == picture[row * 8 + x]);
        }
    }
    CHECK(AT(60, 30) == 11 && AT(61, 30) == 7 && AT(62, 30) == 12 && AT(63, 30) == 13);
    CHECK(AT(60, 31) == 21 && AT(61, 31) == 22 && AT(62, 31) == 7 && AT(63, 31) == 24);
    for (uint32_t i = 0; i < 4; ++i) {
        CHECK(AT(i, 31) == below[i] && surface[W * H + i] == past[i]);
    }
    CHECK(AT(20, 20) == 13 && AT(21, 20) == 5 && AT(27, 21) == 13 && AT(26, 21) == 5);
    OK(gfx_bitmap_free(bits));
    return pane_scrolls();
}

/* Presents, then waits until the parent has taken the damage. */
static int32_t present(uint32_t n)
{
    uint32_t fence = 0;

    /* The second present is a flush: in a pane session gfx_flush marks damage as gfx_present. */
    OK(n == 1 ? gfx_flush(0, &fence) : gfx_present(&fence));
    fences[n] = fence;
    phase = (int32_t)n + 1;
    while (phase == (int32_t)n + 1) {
        TaskSleep(10);
    }
    return 0;
}

static int32_t pane(void)
{
    uint32_t frame = 0;
    uint32_t handle = 0;
    int32_t result;

    REFUSED(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    REFUSED(gfx_open(CONS32_GFX_DIRECT_640, 0));
    OK(gfx_open(CONS32_GFX_DEFAULT, 0));
    CHECK(gfx_open(CONS32_GFX_DEFAULT, 0) == CONS32_DEVICE_BUSY);
    result = refusals();
    if (result == 0) {
        result = drawing();
    }
    if (result == 0) {
        result = present(0);
    }
    if (result == 0) {
        result = bitmaps();
    }
    if (result == 0) {
        result = present(1);
    }
    if (result == 0) {
        result = pane_clipped();
    }
    if (result == 0) {
        result = present(2);
    }
    if (result != 0) {
        return result;
    }
    OK(gfx_palette_set(20, 0x123456u));
    CHECK(CONS32_PALETTE[20] == 0x123456u);
    REFUSED(gfx_palette_set(3, 0x111111u));
    OK(gfx_wait_frame(&frame));
    OK(gfx_close());
    OK(gfx_open(CONS32_GFX_DEFAULT, 0));
    OK(gfx_bitmap_alloc(64, 32, &handle));
    OK(gfx_close());
    return 0;
}

static void child(void)
{
    child_result = pane();
    phase = 9;
}

/* Waits for the child to reach phase n, or to end, and takes the damage. */
static void take(int32_t console, int32_t n)
{
    int32_t rect[4] = {0, 0, 0, 0};
    int32_t got;

    while (phase != n && phase != 9) {
        TaskSleep(10);
    }
    got = ConDamageTake(console, rect);
    Print("PANE damage %d fence %d: %d %d %d %d %d\n", n, fences[n - 1], got, rect[0], rect[1], rect[2],
          rect[3]);
    if (phase == n) {
        phase = n + 10;
    }
}

int32_t main(void)
{
    int32_t console = ConCreatePixels(W, H);
    int32_t task;

    if (console < 0 || ConSurface(console, &surface, NULL, NULL) != 0) {
        Print("PANE no pixel console %d\n", console);
        return 1;
    }
    ConChildren(console);
    task = TaskSpawnFn(&child, "pane", TASK_INTERACTIVE, 0);
    ConChildren(0);
    take(console, 1);
    take(console, 2);
    take(console, 3);
    TaskWait(task);
    if (child_result != 0) {
        Print("PANE check %d\n", child_result);
        return 1;
    }
    Print("PANE checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
