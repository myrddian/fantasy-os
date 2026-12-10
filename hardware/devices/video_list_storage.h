/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_LIST_STORAGE_H
#define CONS32_VIDEO_LIST_STORAGE_H

#include "graphics_layout.h"
#include "internal.h"
#include "sound_pcm.h"

/* Word numbers in the v16 device suffix, independent of host structure padding. */
enum video_list_word {
    VIDEO_LIST_STAGE_CHANNEL = 260,
    VIDEO_LIST_STAGE_GENERATION,
    VIDEO_LIST_STAGE_TARGET,
    VIDEO_LIST_STAGE_ARMED,
    VIDEO_LIST_QUEUE_CHANNEL,
    VIDEO_LIST_QUEUE_GENERATION,
    VIDEO_LIST_QUEUE_BASE,
    VIDEO_LIST_QUEUE_BYTES,
    VIDEO_LIST_QUEUE_ADMITTED,
    VIDEO_LIST_QUEUE_ORPHAN,
    VIDEO_LIST_STAGE_COVERAGE,
    VIDEO_LIST_STAGE_VALUES = 284,
};

#define VIDEO_LIST_STAGE_WORDS 328u
#define VIDEO_LIST_STAGE_BITMAP_WORDS 11u

typedef struct {
    uint32_t channel; /* Channel index plus one. */
    uint32_t generation;
} VideoListOwner;

static inline uint32_t video_list_read(const uint8_t *state, enum video_list_word word)
{
    return le_read(state + graphics_layout(state)->seq_device + 4 * word);
}

static inline void video_list_write(uint8_t *state, enum video_list_word word, uint32_t value)
{
    le_write(state + graphics_layout(state)->seq_device + 4 * word, value);
}

static inline bool video_list_owner_matches(VideoListOwner first, VideoListOwner second)
{
    return first.channel == second.channel && first.generation == second.generation;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
