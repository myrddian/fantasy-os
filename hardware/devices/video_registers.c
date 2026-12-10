/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_internal.h"

#include "gfx2_internal.h"
#include "video_extension_internal.h"
#include "video_regions.h"

enum video_access { UNMAPPED, READ_ONLY, READ_WRITE };

typedef struct {
    enum video_word word;
    enum video_access access;
} VideoRegister;

static const VideoRegister registers[VIDEO_SCENE_COPPER_REG / 4] = {
    [0x000 / 4] = {VIDEO_STATE, READ_ONLY},
    [0x008 / 4] = {VIDEO_FRAME, READ_ONLY},
    [0x00c / 4] = {VIDEO_PUBLISHED, READ_ONLY},
    [0x010 / 4] = {VIDEO_RASTER, READ_WRITE},
    [0x014 / 4] = {VIDEO_SCENE_SIZE, READ_WRITE},
    [0x018 / 4] = {VIDEO_BACKDROP, READ_WRITE},
    [0x01c / 4] = {VIDEO_SPRITE_RESULT, READ_ONLY},
    [0x020 / 4] = {VIDEO_SPRITE_SAMPLES, READ_ONLY},
    [0x024 / 4] = {VIDEO_RENDER_EDGES, READ_ONLY},
    [0x040 / 4] = {VIDEO_BG0_CONTROL, READ_WRITE},
    [0x044 / 4] = {VIDEO_BG0_SCROLL, READ_WRITE},
    [0x060 / 4] = {VIDEO_BG1_CONTROL, READ_WRITE},
    [0x064 / 4] = {VIDEO_BG1_SCROLL, READ_WRITE},
    [0x068 / 4] = {VIDEO_BG1_PA, READ_WRITE},
    [0x06c / 4] = {VIDEO_BG1_PB, READ_WRITE},
    [0x070 / 4] = {VIDEO_BG1_PC, READ_WRITE},
    [0x074 / 4] = {VIDEO_BG1_PD, READ_WRITE},
    [0x078 / 4] = {VIDEO_BG1_REF_X, READ_WRITE},
    [0x07c / 4] = {VIDEO_BG1_REF_Y, READ_WRITE},
    [0x080 / 4] = {VIDEO_PRESENT_CONTROL, READ_WRITE},
    [0x084 / 4] = {VIDEO_PRESENT_ORIGIN, READ_WRITE},
    [0x088 / 4] = {VIDEO_CLIP_ORIGIN, READ_WRITE},
    [0x08c / 4] = {VIDEO_CLIP_SIZE, READ_WRITE},
    [0x090 / 4] = {VIDEO_PRESENT_KEY, READ_WRITE},
};

static VideoRegister decode(uint32_t offset)
{
    if ((offset & 3u) || offset >= VIDEO_SCENE_COPPER_REG) {
        return (VideoRegister){0};
    }
    return registers[offset / 4];
}

uint32_t cons32_video_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    /* A V2 machine answers its register page and the V1 registers peripherals v14 keeps. A
     * retired V1 offset reads as unmapped and never reaches the V1 word it once named. */
    if (graphics_is_v2(state)) {
        if (offset >= GFX2_PAGE_BASE) {
            return offset < GFX2_PAGE_END && gfx2_register_peek(state, offset, value);
        }
        if (!gfx2_v1_register_kept(offset)) {
            return 0;
        }
    }
    if (video_region_register(offset)) {
        *value = video_region_peek(state, offset);
        return 1;
    }
    if (offset >= VIDEO_PAGE2_BASE) {
        return video_page2_peek(state, offset, value);
    }
    if (video_glyph_register(offset)) {
        *value = video_glyph_peek(state, offset);
        return 1;
    }
    if (offset >= VIDEO_SCENE_COPPER_REG) {
        return video_extension_register_peek(state, offset, value);
    }
    VideoRegister reg = decode(offset);
    if (reg.access == UNMAPPED) {
        return 0;
    }
    *value = video_read(state, reg.word);
    if (reg.word == VIDEO_STATE) {
        *value |= video_read(state, VIDEO_DROPPED) << 2;
    }
    return 1;
}

bool video_register_mapped(const uint8_t *state, uint32_t offset)
{
    if (video_region_register(offset)) {
        return true;
    }
    if (offset >= VIDEO_PAGE2_BASE) {
        return video_page2_mapped(offset);
    }
    if (video_glyph_register(offset)) {
        return true;
    }
    if (offset >= VIDEO_SCENE_COPPER_REG) {
        return video_extension_register_mapped(state, offset);
    }
    return offset == 4 || decode(offset).access != UNMAPPED;
}

uint64_t video_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    if (!write) {
        uint32_t value;
        if (!cons32_video_peek(state, offset, &value)) {
            return offset == 4 || video_extension_register_write_only(offset)
                       ? BUS_REFUSAL(DIRECTION) : BUS_FAILURE;
        }
        return CONS32_BUS_READY | value;
    }
    if (offset == 4) {
        return data == 1 ? video_submit(state) : BUS_REFUSAL(VALUE);
    }
    if (video_region_register(offset)) {
        return video_region_write(state, offset, data);
    }
    if (offset >= VIDEO_PAGE2_BASE) {
        return video_page2_write(state, offset, data);
    }
    if (video_glyph_register(offset)) {
        return video_glyph_write(state, offset, data);
    }
    if (offset >= VIDEO_SCENE_COPPER_REG) {
        return video_extension_register_write(state, offset, data);
    }

    VideoRegister reg = decode(offset);
    if (reg.access == UNMAPPED) {
        return BUS_FAILURE;
    }
    if (reg.access == READ_ONLY) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (!video_word_valid(reg.word, data)) {
        return BUS_REFUSAL(VALUE);
    }
    video_write(state, reg.word, data);
    return CONS32_BUS_READY;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
