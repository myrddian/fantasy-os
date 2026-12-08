/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sequencer-av-data.h"

#include "sound_internal.h"

int32_t av_wave(uint32_t index, uint32_t side)
{
    return (int32_t)((index * (side == 0 ? 107u : 137u) + 1111u * side) % 15000u) - 7500;
}

static int32_t scaled(int32_t value)
{
    return sound_asr(value * 255, 8);
}

uint32_t av_audio_word(uint32_t index)
{
    uint32_t left = (uint16_t)scaled(scaled(av_wave(index, 0)));
    uint32_t right = (uint16_t)scaled(scaled(av_wave(index, 1)));
    return left | (right << 16);
}

void av_sound_write(Bench *bench, uint32_t reg, uint32_t value)
{
    assert(cons32_devices_bus(bench->devices, CONS32_BUS_WRITE, reg, value, 15) == CONS32_BUS_READY);
}

void av_start_legacy(Bench *bench, uint32_t frames, bool resident)
{
    for (uint32_t side = 0; side < 2; side++) {
        uint32_t address = 2 * frames * side;
        av_sound_write(bench, SOUND_ADDR, address);
        for (uint32_t i = 0; i < frames; i += 2) {
            uint32_t word = (uint16_t)av_wave(i, side) | ((uint32_t)(uint16_t)av_wave(i + 1, side) << 16);
            av_sound_write(bench, SOUND_DATA, word);
        }
        uint32_t channel = SOUND_ADDR + 0x100 + 64 * side;
        av_sound_write(bench, channel, address);
        av_sound_write(bench, channel + 4, frames);
        av_sound_write(bench, channel + 12, resident ? 0 : frames);
        av_sound_write(bench, channel + 16, 65536);
        av_sound_write(bench, channel + 20, 255);
        av_sound_write(bench, channel + 24, 255 * side);
        av_sound_write(bench, channel + 28, 3);
    }
}

static uint32_t color(uint32_t index)
{
    return UINT32_C(0x204020) + 257 * index;
}

static uint32_t stage_address(uint32_t word)
{
    if (word < 5) {
        return CONS32_VIDEO_BASE + 0x80 + 4 * word;
    }
    if (word < 8) {
        return CONS32_VIDEO_BASE + 0xf0 + 4 * (word - 5);
    }
    if (word < 72) {
        return CONS32_VIDEO_BASE + 0x200 + 4 * (word - 8);
    }
    return UINT32_C(0xf0252000) + 4 * (word - 72);
}

void av_prepare_stage(Bench *bench, uint32_t frame)
{
    uint32_t values[STAGE_WORDS] = {1, 0, 0, 0x01e00280, 0, 0, 0, 0, 0, 0x01e00280};
    values[73] = color(frame);
    for (uint32_t i = 0; i < STAGE_WORDS; i++) {
        le_write(bench->ram + STAGE + 4 * i, values[i]);
        le_write(bench->ram + VIDEO_SOURCE + 8 * i, stage_address(i));
        le_write(bench->ram + VIDEO_SOURCE + 8 * i + 4, values[i]);
    }
}

uint32_t av_verify_audio(Bench *bench, uint32_t base, uint32_t hash)
{
    int16_t samples[2 * SAMPLES];
    assert(cons32_audio_read(bench->devices, samples, SAMPLES) == SAMPLES);
    for (uint32_t i = 0; i < SAMPLES; i++) {
        uint32_t word = av_audio_word(base + i);
        int16_t left = (int16_t)scaled(sound_signed_i16(word & 0xffff));
        int16_t right = (int16_t)scaled(sound_signed_i16(word >> 16));
        if (left != samples[2 * i] || right != samples[2 * i + 1]) {
            fprintf(stderr, "sample %u expected %d,%d observed %d,%d\n", base + i, left, right,
                    samples[2 * i], samples[2 * i + 1]);
            abort();
        }
        hash = (hash ^ (uint16_t)left) * UINT32_C(16777619);
        hash = (hash ^ (uint16_t)right) * UINT32_C(16777619);
    }
    return hash;
}

void av_verify_frame(Bench *bench, uint8_t *pixels, uint32_t frame)
{
    uint32_t width, height;
    assert(cons32_video_compose(bench->devices, pixels, CONS32_COMPOSE_MAX_BYTES, &width, &height));
    assert(width == 640 && height == 480);
    uint32_t pixel = (uint32_t)pixels[0] << 16 | (uint32_t)pixels[1] << 8 | pixels[2];
    assert(pixel == color(frame));
    for (uint32_t i = 3; i < width * height * 3; i++) {
        assert(pixels[i] == 0);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
