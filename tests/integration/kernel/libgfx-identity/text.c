/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "identity.h"

/* identity_text, font_cache and text_limit (Graphics V2 Stage 7, Task 6), six checkpoints of
 * raster text: strings of 1, 5 and 128 glyphs, opaque and transparent, in replace (1) and in the
 * logic modes (2); strings that the session clip and the page cut, one of them inside a glyph
 * (3); XOR opaque text drawn twice, which restores the page, beside one drawn once (4); the font
 * rows, which are read from Font RAM on a glyph's first use after an open or a gfx_font_reload
 * and not again (5 and 6); and the step form in a direct session (6). What the V1 driver draws
 * is asserted where its page is CPU memory (ruling L5); the harness compares the rest. */

#define DOT 200u /* row 0 is 10000001 and row 15 is 00011000 */
#define BAR 201u /* every row is 11110000 */
#define MIX 202u /* every row differs */
#define NEW 203u /* the glyph whose rows change while the program runs */
#define LIMIT 128u /* glyphs in one text call */
#define PIXEL_1024(x, y) CONS32_HIRES_FRAMEBUFFER[(uint32_t)(y) * 1024u + (uint32_t)(x)]

static uint8_t line[LIMIT + 1u];
static const uint8_t hello[5] = {'H', 'e', DOT, MIX, BAR};
static const uint8_t one[1] = {MIX};

static void glyph_rows(uint32_t glyph, uint32_t first, uint32_t rest)
{
    CONS32_FONT_RAM[glyph * 16u] = (uint8_t)first;
    for (uint32_t row = 1; row < 16u; row++) {
        CONS32_FONT_RAM[glyph * 16u + row] = (uint8_t)rest;
    }
}

static void font_setup(void)
{
    glyph_rows(DOT, 0x81u, 0);
    CONS32_FONT_RAM[DOT * 16u + 15u] = 0x18u;
    glyph_rows(BAR, 0xF0u, 0xF0u);
    for (uint32_t row = 0; row < 16u; row++) {
        CONS32_FONT_RAM[MIX * 16u + row] = (uint8_t)((0x80u >> (row & 7u)) | (row * 17u));
    }
    for (uint32_t i = 0; i < sizeof(line); i++) {
        line[i] = (uint8_t)(i % 5u == 4u ? DOT + i % 3u : 33u + i % 90u);
    }
}

/* Bands of colour under the text, so that a transparent background and a logic mode show. */
static int32_t backdrop(uint32_t width, uint32_t height)
{
    for (uint32_t band = 0; band * 24u < height; band++) {
        OK(gfx_fill(0, (int32_t)(band * 24u), width, 24, 0x21u + band * 5u));
    }
    return 0;
}

/* The three lengths at one row: a glyph, five, and the longest string, which the page cuts. */
static int32_t lengths(int32_t y, uint32_t fg, uint32_t bg)
{
    OK(gfx_text(17, y, one, 1, fg, bg));
    OK(gfx_text(101, y, hello, 5, fg, bg));
    OK(gfx_text(0, y + 20, line, LIMIT, fg, bg));
    OK(gfx_text(203, y + 40, line, LIMIT, fg ^ 0x55u, bg));
    OK(gfx_text(-5, y + 60, line + 1, LIMIT, fg ^ 0xAAu, bg));
    return 0;
}

static int32_t replace(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    OK(identity_palette());
    font_setup();
    OK(gfx_font_reload());
    OK(backdrop(1024, 768));
    OK(lengths(10, 0x0Fu, 0x60u));
    OK(lengths(110, 0xF1u, CONS32_GFX_TRANSPARENT));
    OK(gfx_text(300, 250, line, 0, 1, 2));
    OK(gfx_text(1019, 760, hello, 5, 0x77u, 0x12u));
    OK(gfx_text(40, -9, hello, 5, 0x78u, 0x13u));
    OK(identity_show(1));
    return 0;
}

static int32_t logic(void)
{
    static const uint32_t modes[3] = {CONS32_GFX_XOR, CONS32_GFX_AND, CONS32_GFX_OR};

    OK(backdrop(1024, 768));
    for (uint32_t i = 0; i < 3u; i++) {
        OK(gfx_blit_mode(modes[i]));
        OK(lengths(10 + (int32_t)i * 200, 0x3Cu, 0x55u));
        OK(lengths(100 + (int32_t)i * 200, 0xC3u, CONS32_GFX_TRANSPARENT));
    }
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(identity_show(2));
    return 0;
}

/* A clip that cuts the first glyph inside its byte, one that cuts a string on all four sides,
 * the same under XOR with a background, and strings that lie outside the clip. */
static int32_t clipped(void)
{
    OK(backdrop(1024, 768));
    OK(gfx_clip(203, 160, 100, 16));
    OK(gfx_text(200, 160, hello, 5, 5, 6));
    OK(gfx_clip(401, 205, 51, 7));
    OK(gfx_text(390, 200, line, 10, 0x9Au, 0x31u));
    OK(gfx_clip(77, 301, 222, 9));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_text(60, 297, line, LIMIT, 0x0Fu, 0x50u));
    OK(gfx_text(70, 299, line, 30, 0xF0u, CONS32_GFX_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_text(300, 301, hello, 5, 1, 2));
    OK(gfx_text(77, 310, hello, 5, 1, 2));
    OK(gfx_text(-32768, 301, hello, 5, 1, 2));
    OK(gfx_clip(1001, 700, 23, 68));
    OK(gfx_text(-30, 730, line, LIMIT, 0xEEu, 0x44u));
    OK(gfx_text(990, 760, line, LIMIT, 0xDDu, CONS32_GFX_TRANSPARENT));
    OK(gfx_clip(0, 0, 1024, 768));
    OK(identity_show(3));
    return 0;
}

/* XOR opaque text drawn twice restores the page, with the same batch or a frame between the two.
 * The string drawn once shows that either was drawn at all. */
static int32_t twice(void)
{
    uint32_t fence;

    OK(backdrop(1024, 768));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_text(50, 50, line, LIMIT, 0x0Fu, 0x50u));
    OK(gfx_text(50, 50, line, LIMIT, 0x0Fu, 0x50u));
    OK(gfx_text(50, 90, hello, 5, 0x0Fu, 0x50u));
    OK(gfx_text(11, 130, line, 77, 0xA5u, 0x5Au));
    OK(gfx_flush(0, &fence));
    OK(gfx_text(11, 130, line, 77, 0xA5u, 0x5Au));
    OK(gfx_text(11, 170, line, 77, 0xA5u, CONS32_GFX_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(identity_show(4));
    OK(gfx_close());
    return 0;
}

/* font_cache and the reload: glyph NEW drawn, changed in Font RAM and drawn again keeps its
 * first rows, in a new colour too. After gfx_font_reload it has the changed rows. */
static int32_t reload(void)
{
    static const uint8_t glyph[1] = {NEW};
    int32_t v1;

    glyph_rows(NEW, 0x81u, 0);
    OK(gfx_open(CONS32_GFX_BUFFERED_1024, 0));
    v1 = !v2_driver();
    OK(backdrop(1024, 96));
    OK(gfx_fill(30, 30, 120, 18, 19));
    OK(gfx_text(30, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    glyph_rows(NEW, 0x40u, 0x3Cu);
    OK(gfx_text(40, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    OK(gfx_text(50, 30, glyph, 1, 94, 18));
    CHECK(!v1 || (PIXEL_1024(30, 30) == 0 && PIXEL_1024(31, 30) == 19));
    CHECK(!v1 || (PIXEL_1024(40, 30) == 0 && PIXEL_1024(41, 30) == 19 && PIXEL_1024(47, 30) == 0));
    CHECK(!v1 || (PIXEL_1024(50, 30) == 94 && PIXEL_1024(51, 30) == 18 && PIXEL_1024(52, 31) == 18));
    OK(gfx_font_reload());
    OK(gfx_text(60, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    OK(gfx_text(70, 30, hello, 5, 7, 8));
    CHECK(!v1 || (PIXEL_1024(60, 30) == 19 && PIXEL_1024(61, 30) == 0 && PIXEL_1024(62, 31) == 0));
    /* Changed once more and not reloaded: the next session reads it on its first use. */
    glyph_rows(NEW, 0xFFu, 0x18u);
    OK(gfx_text(120, 30, glyph, 1, 0, CONS32_GFX_TRANSPARENT));
    CHECK(!v1 || (PIXEL_1024(120, 30) == 19 && PIXEL_1024(121, 30) == 0));
    OK(identity_show(5));
    OK(gfx_close());
    return 0;
}

/* gfx_text_begin run to its end, a glyph a step as gfx_progress asks. */
static int32_t stepped(int32_t x, int32_t y, const uint8_t *glyphs, uint32_t count, uint32_t fg,
                       uint32_t bg)
{
    Cons32GfxProgress next;
    Cons32DeviceStatus status = gfx_text_begin(x, y, count, fg, bg);
    uint32_t steps = 0;

    while (status == CONS32_DEVICE_PENDING) {
        IS(gfx_progress(&next), CONS32_DEVICE_PENDING);
        CHECK(next.length <= 1u && next.offset < count && ++steps < 100000u);
        if (next.length == 0 && next.wait == CONS32_GFX_WAIT_FRAME) {
            WaitFrame();
        }
        IS(gfx_step(glyphs + next.offset, next.length + 1u, NULL), CONS32_DEVICE_INVALID);
        status = gfx_step(glyphs + next.offset, next.length, NULL);
    }
    OK(status);
    IS(gfx_progress(&next), CONS32_DEVICE_INVALID);
    return 0;
}

/* A direct session: the step form, text_limit, and glyph NEW with the rows the session before
 * left in Font RAM, since a session reads a glyph's rows on its first use. */
static int32_t direct(void)
{
    static const uint8_t glyph[1] = {NEW};
    uint32_t fence;

    OK(gfx_open(CONS32_GFX_DIRECT_640, 0));
    OK(backdrop(640, 480));
    OK(gfx_text(8, 8, glyph, 1, 0xFFu, 0));
    OK(stepped(100, 40, hello, 5, 0x0Fu, 0x60u));
    OK(stepped(3, 70, line, 80, 0xF1u, CONS32_GFX_TRANSPARENT));
    OK(gfx_flush(0, &fence));
    OK(gfx_clip(13, 100, 500, 11));
    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(stepped(10, 98, line, LIMIT, 0x3Cu, 0x55u));
    OK(stepped(-700, 98, line, 5, 0x3Cu, 0x55u));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_clip(0, 0, 640, 480));
    OK(gfx_text(0, 464, line, 80, 0x11u, 0xEEu));

    IS(gfx_text(0, 200, line, LIMIT + 1u, 1, 2), CONS32_DEVICE_INVALID);
    IS(gfx_text_begin(0, 200, LIMIT + 1u, 1, 2), CONS32_DEVICE_INVALID);
    IS(gfx_text(0, 200, line, 5, 256, 2), CONS32_DEVICE_INVALID);
    IS(gfx_text(0, 200, line, 5, 1, CONS32_GFX_TRANSPARENT + 1u), CONS32_DEVICE_INVALID);
    IS(gfx_text(0, 200, NULL, 5, 1, 2), CONS32_DEVICE_INVALID);
    IS(gfx_text_begin(0, 200, 5, 1, 2), CONS32_DEVICE_PENDING);
    IS(gfx_text(0, 220, line, 5, 1, 2), CONS32_DEVICE_BUSY);
    OK(gfx_cancel());
    OK(identity_show(6));
    OK(gfx_close());
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {replace, logic, clipped, twice, reload, direct};

    return identity_run("text", tests, sizeof(tests) / sizeof(tests[0]));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
