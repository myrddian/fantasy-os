/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"
#include "video_internal.h"

/* The video register page F005C100-F005C1FF, peripherals v11. Registers take aligned full-word
 * accesses. Offsets with no entry are unmapped and answer ERROR in both profiles. */

#define VIDEO_BLIT_MODE_REG UINT32_C(0x100)
#define VIDEO_BLIT_END_XY_REG UINT32_C(0x104)
#define VIDEO_BLIT_QUEUE_REG UINT32_C(0x108)
#define VIDEO_BLIT_QUEUE_CONTROL_REG UINT32_C(0x10c)
#define VIDEO_BLIT_QUEUE_STATUS_REG UINT32_C(0x110)

static bool page2_word(uint32_t offset, enum video_word *word)
{
    switch (offset) {
    case VIDEO_BLIT_MODE_REG:
        *word = VIDEO_BLIT_MODE;
        return true;
    case VIDEO_BLIT_END_XY_REG:
        *word = VIDEO_BLIT_END_XY;
        return true;
    case VIDEO_BLIT_QUEUE_REG:
        *word = VIDEO_BLIT_QUEUE;
        return true;
    case VIDEO_BLIT_QUEUE_CONTROL_REG:
        *word = VIDEO_BLIT_QUEUE_CONTROL;
        return true;
    case VIDEO_BLIT_QUEUE_STATUS_REG:
        *word = VIDEO_BLIT_QUEUE_STATUS;
        return true;
    default:
        return false;
    }
}

bool video_page2_mapped(uint32_t offset)
{
    enum video_word word;
    return page2_word(offset, &word);
}

bool video_page2_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    enum video_word word;
    if (!page2_word(offset, &word)) {
        return false;
    }
    *value = video_read(state, word);
    return true;
}

uint64_t video_page2_write(uint8_t *state, uint32_t offset, uint32_t value)
{
    enum video_word word;
    if (!page2_word(offset, &word)) {
        return BUS_FAILURE;
    }
    if (word == VIDEO_BLIT_QUEUE_STATUS) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (word == VIDEO_BLIT_QUEUE) {
        return video_blit_queue_write(state, value);
    }
    if (!video_word_valid(word, value)) {
        return BUS_REFUSAL(VALUE);
    }
    video_write(state, word, value);
    return CONS32_BUS_READY;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
