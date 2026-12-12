/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "graphics_layout.h"
#include "video_stage.h"

#include "video_internal.h"
#include "video_list_queue.h"
#include "video_regions.h"

#include <string.h>

enum { GLYPH_WORD = 5, REGION_WORD = 8, PALETTE_WORD = 72 };

_Static_assert(PALETTE_WORD + VIDEO_PALETTE_BYTES / 4 == VIDEO_LIST_STAGE_WORDS,
               "staging palette ends with the bank");
_Static_assert(VIDEO_LIST_STAGE_VALUES + VIDEO_LIST_STAGE_WORDS <=
                   (CONS32_DEVICE_BYTES - SOUND_PCM_OFFSET) / 4,
               "graphics stage fits the v19 device suffix");

static enum video_word stage_register(uint32_t word)
{
    return word < GLYPH_WORD ? VIDEO_PRESENT_CONTROL + word
                             : VIDEO_GLYPH_CONTROL + word - GLYPH_WORD;
}

static bool stage_value_valid(uint32_t word, uint32_t value)
{
    if (word < REGION_WORD) {
        return video_word_valid(stage_register(word), value);
    }
    return word < PALETTE_WORD || value <= UINT32_C(0xffffff);
}

VideoListOwner video_stage_owner(const uint8_t *state)
{
    return (VideoListOwner){video_list_read(state, VIDEO_LIST_STAGE_CHANNEL),
                            video_list_read(state, VIDEO_LIST_STAGE_GENERATION)};
}

uint64_t video_stage_write(uint8_t *state, VideoListOwner owner, uint32_t word, uint32_t value)
{
    if (word >= VIDEO_LIST_STAGE_WORDS || !stage_value_valid(word, value)) {
        return BUS_REFUSAL(VALUE);
    }
    VideoListOwner current = video_stage_owner(state);
    if ((current.channel != 0 && !video_list_owner_matches(current, owner)) ||
        video_list_read(state, VIDEO_LIST_STAGE_ARMED) != 0) {
        return BUS_REFUSAL(BUSY);
    }
    enum video_list_word coverage = VIDEO_LIST_STAGE_COVERAGE + word / 32;
    video_list_write(state, VIDEO_LIST_STAGE_CHANNEL, owner.channel);
    video_list_write(state, VIDEO_LIST_STAGE_GENERATION, owner.generation);
    video_list_write(state, VIDEO_LIST_STAGE_VALUES + word, value);
    video_list_write(state, coverage, video_list_read(state, coverage) | (1u << (word % 32)));
    return CONS32_BUS_READY;
}

bool video_stage_blocks_write(const uint8_t *state, uint32_t address)
{
    if (video_list_read(state, VIDEO_LIST_STAGE_CHANNEL) == 0) {
        return false;
    }
    uint32_t offset = address - CONS32_VIDEO_BASE;
    return (offset >= 0x80 && offset <= 0x90) || video_glyph_register(offset) ||
           video_region_register(offset) || address - UINT32_C(0xf0252000) < VIDEO_PALETTE_BYTES;
}

bool video_stage_enables_glyph(const uint8_t *state)
{
    return (video_list_read(state, VIDEO_LIST_STAGE_VALUES + GLYPH_WORD) & 1u) != 0;
}

bool video_stage_complete(const uint8_t *state)
{
    for (uint32_t i = 0; i < VIDEO_LIST_STAGE_BITMAP_WORDS - 1; i++) {
        if (video_list_read(state, VIDEO_LIST_STAGE_COVERAGE + i) != UINT32_MAX) {
            return false;
        }
    }
    return video_list_read(state, VIDEO_LIST_STAGE_COVERAGE + VIDEO_LIST_STAGE_BITMAP_WORDS - 1) ==
           (1u << (VIDEO_LIST_STAGE_WORDS % 32)) - 1;
}

void video_stage_arm(uint8_t *state, uint32_t target)
{
    video_list_write(state, VIDEO_LIST_STAGE_TARGET, target);
    video_list_write(state, VIDEO_LIST_STAGE_ARMED, 1);
}

void video_stage_clear(uint8_t *state)
{
    memset(state + graphics_layout(state)->seq_device + 4 * VIDEO_LIST_STAGE_CHANNEL, 0, 4 * 4);
    memset(state + graphics_layout(state)->seq_device + 4 * VIDEO_LIST_STAGE_COVERAGE, 0,
           4 * VIDEO_LIST_STAGE_BITMAP_WORDS);
    uint8_t *values = state + graphics_layout(state)->seq_device + 4 * VIDEO_LIST_STAGE_VALUES;
    memset(values, 0, 4 * VIDEO_LIST_STAGE_WORDS);
}

VideoListOwner video_stage_latch(uint8_t *state, uint32_t frame)
{
    if (!video_list_read(state, VIDEO_LIST_STAGE_ARMED) ||
        video_list_read(state, VIDEO_LIST_STAGE_TARGET) != frame) {
        return (VideoListOwner){0};
    }
    VideoListOwner owner = video_stage_owner(state);
    /* The Blitter advanced first on this edge. Failure of this generation's queue
     * cancels its stage, while the ordinary blank and other owners still publish. */
    if (video_list_owner_matches(owner, video_list_queue_owner(state)) &&
        !video_blit_status_busy(state) &&
        ((video_read(state, VIDEO_BLIT_QUEUE_STATUS) >> 4) & 0xf)) {
        return (VideoListOwner){0};
    }
    for (uint32_t i = 0; i < REGION_WORD; i++) {
        video_write(state, stage_register(i), video_list_read(state, VIDEO_LIST_STAGE_VALUES + i));
    }
    const uint8_t *bank = state + graphics_layout(state)->seq_device + 4 * VIDEO_LIST_STAGE_VALUES;
    memcpy(state + graphics_layout(state)->region, bank + 4 * REGION_WORD, 4 * VIDEO_REGION_WORDS);
    uint8_t *palette = state + graphics_layout(state)->scene_palette;
    memcpy(palette, bank + 4 * PALETTE_WORD, VIDEO_PALETTE_BYTES);
    video_stage_clear(state);
    return owner;
}

bool video_stage_valid(const uint8_t *state)
{
    VideoListOwner owner = video_stage_owner(state);
    uint32_t armed = video_list_read(state, VIDEO_LIST_STAGE_ARMED);
    uint32_t target = video_list_read(state, VIDEO_LIST_STAGE_TARGET);
    if (owner.channel > 4 || ((owner.channel == 0) != (owner.generation == 0)) || armed > 1 ||
        (!armed && target != 0)) {
        return false;
    }
    if (armed && (owner.channel == 0 || !video_stage_complete(state))) {
        return false;
    }
    bool covered = false;
    for (uint32_t i = 0; i < VIDEO_LIST_STAGE_WORDS; i++) {
        uint32_t value = video_list_read(state, VIDEO_LIST_STAGE_VALUES + i);
        uint32_t bits = video_list_read(state, VIDEO_LIST_STAGE_COVERAGE + i / 32);
        bool present = ((bits >> (i % 32)) & 1u) != 0;
        if (present ? !stage_value_valid(i, value) : value != 0) {
            return false;
        }
        covered = covered || present;
    }
    uint32_t last =
        video_list_read(state, VIDEO_LIST_STAGE_COVERAGE + VIDEO_LIST_STAGE_BITMAP_WORDS - 1);
    return (last >> (VIDEO_LIST_STAGE_WORDS % 32)) == 0 && covered == (owner.channel != 0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
