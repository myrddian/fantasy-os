/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SEQBENCH_AV_DATA_H
#define CONS32_SEQBENCH_AV_DATA_H

#include "cpu_test.h"

enum {
    FRAMES = 60, SAMPLES = 735, CLIP = FRAMES * SAMPLES, BLOCK = 2 * SAMPLES,
    RING = 0x10000, STAGE = 0x60000, DESCRIPTOR = 0x61000, LIST = 0x61100,
    AUDIO_SOURCE = 0x70000, VIDEO_SOURCE = 0x74000, SRAM_RIGHT = 4 * BLOCK,
    STAGE_WORDS = 328
};

#define SOUND_ADDR UINT32_C(0xf005b000)
#define SOUND_DATA UINT32_C(0xf005b004)

int32_t av_wave(uint32_t index, uint32_t side);
uint32_t av_audio_word(uint32_t index);
void av_sound_write(Bench *bench, uint32_t reg, uint32_t value);
void av_start_legacy(Bench *bench, uint32_t frames, bool resident);
void av_prepare_stage(Bench *bench, uint32_t frame);
uint32_t av_verify_audio(Bench *bench, uint32_t base, uint32_t hash);
void av_verify_frame(Bench *bench, uint8_t *pixels, uint32_t frame);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
