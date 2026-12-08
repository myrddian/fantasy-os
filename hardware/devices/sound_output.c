/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

void sound_mix_add(SoundMix *mix, int32_t value, uint32_t pan, bool filtered)
{
    if (filtered) {
        mix->filter_in += value;
        return;
    }
    mix->left += sound_asr(value * (int32_t)(255 - pan), 8);
    mix->right += sound_asr(value * (int32_t)pan, 8);
}

int16_t sound_mix_side(int32_t sum, uint32_t master)
{
    return clamp_i16(sound_asr(sum * (int32_t)master, 8));
}

static void queue_frame(uint8_t *state, int16_t left, int16_t right)
{
    uint32_t head = sound_read(state, SOUND_RING_HEAD);
    uint32_t count = sound_read(state, SOUND_RING_COUNT);
    uint32_t slot = (head + count) % CONS32_SAMPLE_CAPACITY;
    uint32_t packed = (uint16_t)left | (uint32_t)(uint16_t)right << 16;
    le_write(state + SOUND_RING_OFFSET + 4 * slot, packed);
    if (count == CONS32_SAMPLE_CAPACITY) {
        sound_write(state, SOUND_RING_HEAD, (head + 1) % CONS32_SAMPLE_CAPACITY);
    } else {
        sound_write(state, SOUND_RING_COUNT, count + 1);
    }
}

void sound_tick_ingress(uint8_t *state, uint32_t packed)
{
    uint32_t accumulator = sound_read(state, SOUND_ACCUMULATOR) + CONS32_SAMPLE_RATE;
    if (accumulator < SOUND_CLOCK_RATE) {
        sound_write(state, SOUND_ACCUMULATOR, accumulator);
        return;
    }
    sound_write(state, SOUND_ACCUMULATOR, accumulator - SOUND_CLOCK_RATE);

    SoundMix mix = {0};
    uint32_t events = sound_channel_frame(state, &mix);
    if (events != 0) {
        sound_write(state, SOUND_STATUS, sound_read(state, SOUND_STATUS) | events);
        irq_raise(state, IRQ_SOUND);
    }
    sound_voice_frame(state, &mix);
    int32_t filtered = sound_filter_frame(state, mix.filter_in);
    mix.left += sound_signed_i16(packed & UINT32_C(0xffff));
    mix.right += sound_signed_i16(packed >> 16);
    uint32_t master = sound_read(state, SOUND_MASTER);
    queue_frame(state, sound_mix_side(mix.left + filtered, master & 255),
                sound_mix_side(mix.right + filtered, master >> 8));
}

uint32_t cons32_audio_read(uint8_t *state, int16_t *frames, uint32_t capacity)
{
    uint32_t count = sound_read(state, SOUND_RING_COUNT);
    uint32_t length = count < capacity ? count : capacity;
    uint32_t head = sound_read(state, SOUND_RING_HEAD);
    for (uint32_t frame = 0; frame < length; frame++) {
        uint32_t slot = (head + frame) % CONS32_SAMPLE_CAPACITY;
        uint32_t packed = le_read(state + SOUND_RING_OFFSET + 4 * slot);
        frames[2 * frame] = sound_signed_i16(packed & 0xffffu);
        frames[2 * frame + 1] = sound_signed_i16(packed >> 16);
    }
    sound_write(state, SOUND_RING_HEAD, (head + length) % CONS32_SAMPLE_CAPACITY);
    sound_write(state, SOUND_RING_COUNT, count - length);
    return length;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
