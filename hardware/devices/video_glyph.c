/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_internal.h"

#include <string.h>

/* Glyph plane memory and registers, peripherals v10. The three registers sit at video offsets
 * 0F0-0F8. Reads return the working values; the scanout uses copies latched at vertical blank. */

#define GLYPH_CONTROL_REG UINT32_C(0x0f0)
#define GLYPH_ORIGIN_REG UINT32_C(0x0f8)
#define GLYPH_CELL_SIZES UINT32_C(3)

bool video_glyph_register(uint32_t offset)
{
    return offset >= GLYPH_CONTROL_REG && offset <= GLYPH_ORIGIN_REG && (offset & 3) == 0;
}

/* Enable in bit 0 and cell size in bits 2:1. Cell size 3 and bits 31:3 are refused. */
bool video_glyph_control_valid(uint32_t value)
{
    return (value & ~UINT32_C(7)) == 0 && (value >> 1) < GLYPH_CELL_SIZES;
}

static enum video_word glyph_word(uint32_t offset)
{
    return (enum video_word)(VIDEO_GLYPH_CONTROL + (offset - GLYPH_CONTROL_REG) / 4);
}

uint32_t video_glyph_peek(const uint8_t *state, uint32_t offset)
{
    return video_read(state, glyph_word(offset));
}

uint64_t video_glyph_write(uint8_t *state, uint32_t offset, uint32_t value)
{
    enum video_word word = glyph_word(offset);
    if (!video_word_valid(word, value)) {
        return BUS_REFUSAL(VALUE);
    }
    video_write(state, word, value);
    return CONS32_BUS_READY;
}

void video_glyph_vblank(uint8_t *state)
{
    for (uint32_t i = 0; i < 3; i++) {
        enum video_word working = (enum video_word)(VIDEO_GLYPH_CONTROL + i);
        enum video_word display = (enum video_word)(VIDEO_DISPLAY_GLYPH_CONTROL + i);
        video_write(state, display, video_read(state, working));
    }
}

void cons32_video_glyph_reset(uint8_t *state)
{
    for (uint32_t i = 0; i < 3; i++) {
        video_write(state, (enum video_word)(VIDEO_GLYPH_CONTROL + i), 0);
        video_write(state, (enum video_word)(VIDEO_DISPLAY_GLYPH_CONTROL + i), 0);
    }
    memset(state + graphics_layout(state)->glyph_map, 0, CONS32_GLYPH_MAP_BYTES);
    memset(state + graphics_layout(state)->glyph_ram, 0, CONS32_GLYPH_RAM_BYTES);
    memcpy(state + graphics_layout(state)->glyph_ram, text_boot_font(), CONS32_FONT_BYTES);
}

bool video_glyph_frame_from(const uint8_t *state, const uint32_t words[3], VideoGlyphFrame *frame)
{
    uint32_t control = words[0];
    if ((control & 1) == 0) {
        return false;
    }

    /* Size 0 is 8 x 16, 1 is 8 x 8 and 2 is 16 x 16. A 16-pixel row is two bytes. */
    uint32_t size = control >> 1;
    uint32_t origin = words[2];
    frame->map = state + graphics_layout(state)->glyph_map;
    frame->glyphs = state + graphics_layout(state)->glyph_ram;
    frame->font = words[1];
    frame->cell_width = size == 2 ? 16 : 8;
    frame->cell_height = size == 1 ? 8 : 16;
    frame->glyph_bytes = frame->cell_height * (frame->cell_width / 8);
    frame->columns = CONS32_HIRES_WIDTH / frame->cell_width;
    frame->rows = CONS32_HIRES_HEIGHT / frame->cell_height;
    frame->origin_x = video_signed_halfword(origin);
    frame->origin_y = video_signed_halfword(origin >> 16);
    return true;
}

void video_glyph_display_words(const uint8_t *state, uint32_t words[3])
{
    for (uint32_t i = 0; i < 3; i++) {
        words[i] = video_read(state, (enum video_word)(VIDEO_DISPLAY_GLYPH_CONTROL + i));
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
