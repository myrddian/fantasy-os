/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "title-art.h"
#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stddef.h>

#define TITLE_STEP_MS 120u

enum Color {
    SKY = 48, SUN, DISTANT, BUILDING, WINDOW, GROUND, GRID, EDGE, SHADOW, WALL, LIP, CHROME,
    STAR, TRACK = STAR + 4
};

static bool painted;
static uint32_t last_ms, phase;

static void box(int x, int y, int w, int h, int color)
{
    if (painted && gfx_fill(x, y, w, h, color) != CONS32_DEVICE_OK) {
        painted = false;
    }
}

static void wire(int x, int y, int u, int v, int color)
{
    if (painted && gfx_line(x, y, u, v, color) != CONS32_DEVICE_OK) {
        painted = false;
    }
}

static uint32_t mix(uint32_t a, uint32_t b, int t, int span)
{
    uint32_t result = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        uint32_t lo = (a >> shift) & 255u, hi = (b >> shift) & 255u;
        result |= ((lo * (span - t) + hi * t) / span) << shift;
    }
    return result;
}

typedef struct Stop {
    int y;
    uint32_t rgb;
} Stop;

static uint32_t gradient(int y, const Stop *stops)
{
    while (stops[1].y <= y) {
        stops++;
    }
    return mix(stops[0].rgb, stops[1].rgb, y - stops[0].y, stops[1].y - stops[0].y);
}

static bool copper(void)
{
    static const Stop sky[] = {{0, 0x070d22}, {88, 0x131535}, {208, 0x322044},
                               {280, 0x63304b}, {331, 0xbb5260}};
    static const Stop sun[] = {{0, 0xffe0a0}, {110, 0xffb36e}, {185, 0xf36865},
                               {240, 0xad4169}, {331, 0x613858}};
    static const Stop chrome[] = {{100, 0xffffff}, {114, 0xe1ffff}, {150, 0x68d9ef},
                                  {162, 0x367aa9}, {164, 0x162950}, {168, 0x192d57},
                                  {170, 0xffe2ad}, {186, 0xf7af8a}, {206, 0xee7590},
                                  {219, 0xbb629e}, {228, 0xf5bed5}, {235, 0xffffff}};
    if (gfx_copper_begin(CONS32_GFX_COPPER_DISPLAY) != CONS32_DEVICE_OK) {
        return false;
    }
    for (int y = 0; y < 331; y += 2) {
        if (gfx_copper_move(y, CONS32_COPPER_RASTER_RGB(SKY), gradient(y, sky)) ||
            gfx_copper_move(y, CONS32_COPPER_RASTER_RGB(SUN), gradient(y, sun))) {
            return false;
        }
        if (y >= 100 && y < 235 &&
            gfx_copper_move(y, CONS32_COPPER_RASTER_RGB(CHROME), gradient(y, chrome))) {
            return false;
        }
    }
    return gfx_copper_commit(NULL) == CONS32_DEVICE_OK;
}

static uint32_t random_word(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state >> 12;
}

static void sky_objects(void)
{
    uint32_t state = 84778;
    for (int i = 0; i < 168; i++) {
        int x = random_word(&state) % 1024, y = random_word(&state) % 275;
        int color = STAR + (i & 3);
        box(x, y, 1 + (i % 5 == 0), 1 + (i % 5 == 0), color);
        if (i % 29 == 0) {
            wire(x - 3, y, x + 3, y, color);
            wire(x, y - 3, x, y + 3, color);
        }
    }
    int radius = 104, reach = 0;
    for (int h = -radius; h <= radius; h += 2) {
        while (reach * reach + h * h < radius * radius) {
            reach++;
        }
        while (reach * reach + h * h > radius * radius) {
            reach--;
        }
        int shinethrough = h < 10 ? 0 : (h - 10) / 14 + 1;
        if (reach && (h < 10 || ((h + radius) % 14) >= shinethrough)) {
            box(512 - reach, 141 + h, reach * 2, 2, SUN);
        }
    }
}

static void skyline(int base, int ink, bool near)
{
    uint32_t state = near ? 15173 : 63823;
    for (int x = -9; x < 1024;) {
        int w = 11 + random_word(&state) % 30;
        int h = 7 + random_word(&state) % (near ? 43 : 64);
        int top = base - h;
        box(x, top, w, h, ink);
        if (w > 27) {
            box(x + 5, top - 6, w / 2, 6, ink);
            wire(x + 9, top - 14, x + 9, top, ink);
        }
        if (near && w > 16) {
            box(x + 4, top + 5, w / 4, 2, WINDOW);
            box(x + w - 5, top + 9, 2, h / 4, DISTANT);
        }
        x += w + 2 + random_word(&state) % 7;
    }
}

/* Eight-row foundry lettering. Each horizontal run is one raised metal stroke. */
static const uint8_t masks[][8] = {
    {126, 127, 99, 99, 126, 124, 110, 103}, {62, 127, 99, 99, 99, 99, 127, 62},
    {126, 127, 99, 126, 126, 99, 127, 126}, {99, 119, 127, 127, 107, 99, 99, 99},
    {28, 62, 119, 99, 127, 127, 99, 99},    {127, 127, 7, 14, 28, 56, 127, 127},
    {127, 127, 96, 124, 124, 96, 127, 127}
};

static void wordmark(int offset, int pad, int color)
{
    static const int order[] = {0, 1, 2, 1, 3, 4, 5, 6};
    for (int i = 0; i < 8; i++) {
        for (int r = 0; r < 8; r++) {
            uint32_t row = masks[order[i]][r];
            int x = 45 + i * 112 + (i >= 4 ? 29 : 0) + (7 - r) * 3 + offset;
            for (int c = 0; c < 7;) {
                int first = c;
                while (c < 7 && (row & (64u >> c))) {
                    c++;
                }
                if (c > first) {
                    box(x + first * 14 - pad, 106 + r * 15 + offset - pad,
                        (c - first) * 14 + 2 * pad, 15 + 2 * pad, color);
                }
                c++;
            }
        }
    }
}

static void deck(void)
{
    box(0, 330, 1024, 438, GROUND);
    for (int i = -14; i <= 14; i++) {
        wire(512 + i * 23, 330, 512 + i * 200, 767, GRID);
    }
    for (int i = 0; i < 28; i++) {
        int y = 332 + i * i * 3 / 5;
        box(0, y, 1024, i > 18 ? 2 : 1, TRACK + (i & 3));
    }
    box(0, 328, 1024, 2, EDGE);
    box(194, 343, 636, 326, SHADOW);
    box(192, 342, 640, 324, EDGE);
    box(194, 344, 636, 320, 40);
    for (int side = 0; side < 2; side++) {
        int x = side ? 819 : 192;
        box(x, 342, 13, 3, 37);
        box(x, 663, 13, 3, 37);
    }
}

static bool glyphs(void)
{
    static const char tagline[] = "A   L I S P   P R O G R A M M I N G   G A M E";
    Cons32GfxGlyphs config = {1, CONS32_GFX_GLYPH_8X16, 0, 0, 0};
    uint32_t cells[128];
    for (int i = 0; i < 128; i++) {
        cells[i] = gfx_glyph_cell(' ', 35, 32, 1);
    }
    for (int y = 0; y < 48; y++) {
        if (gfx_glyph_cells(0, y, cells, 128) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    int length = (int)sizeof(tagline) - 1;
    for (int i = 0; i < length; i++) {
        cells[i] = gfx_glyph_cell(tagline[i], 35, 32, 1);
    }
    return gfx_glyph_cells((128 - length) / 2, 16, cells, length) == CONS32_DEVICE_OK &&
           gfx_glyphs(&config) == CONS32_DEVICE_OK;
}

static bool palette(void)
{
    static const uint32_t ui[] = {0x101823, 0x1b2838, 0x384961, 0xf1f1e1, 0xb0bdd1,
                                  0x7ce9cc, 0xffce78, 0xff92a3, 0x151e2b};
    static const uint32_t art[] = {0x080d22, 0xffce78, 0x543455, 0x211f38, 0xbe6a79, 0x101322,
                                   0x30344c, 0x529292, 0x111326, 0x814e77, 0xcefff3, 0xeafbef};
    for (int i = 0; i < 9; i++) {
        if (gfx_palette_set(32 + i, ui[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    for (int i = 0; i < 12; i++) {
        if (gfx_palette_set(SKY + i, art[i]) != CONS32_DEVICE_OK) {
            return false;
        }
    }
    return true;
}

void rm_title_animate(uint32_t ms)
{
    static const uint32_t stars[] = {0x637394, 0x99abc9, 0xddf8eb, 0x9caec8};
    static const uint32_t grid[] = {0x292e4a, 0x2f3f58, 0x446977, 0x314458};
    uint32_t steps = (ms - last_ms) / TITLE_STEP_MS;
    if (steps == 0) {
        return;
    }
    last_ms += steps * TITLE_STEP_MS;
    phase += steps;
    for (int i = 0; i < 4; i++) {
        gfx_palette_set(STAR + i, stars[(i + phase) & 3]);
        gfx_palette_set(TRACK + i, grid[(i - phase) & 3]);
    }
}

bool rm_title_art_open(void)
{
    if (gfx_open(CONS32_GFX_BUFFERED_1024, 0) != CONS32_DEVICE_OK) {
        return false;
    }
    painted = palette();
    box(0, 0, 1024, 332, SKY);
    sky_objects();
    skyline(325, DISTANT, false);
    skyline(330, BUILDING, true);
    deck();
    wordmark(10, 4, SHADOW);
    wordmark(7, 2, WALL);
    wordmark(0, 2, LIP);
    wordmark(0, 0, CHROME);
    uint32_t now = TimeMs();
    last_ms = now - TITLE_STEP_MS;
    phase = 0;
    rm_title_animate(now);
    if (painted && glyphs() && copper() && gfx_present(NULL) == CONS32_DEVICE_OK) {
        return true;
    }
    rm_title_art_close();
    return false;
}

void rm_title_art_close(void)
{
    gfx_close();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
