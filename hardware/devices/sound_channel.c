/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

enum channel_word {
    CHANNEL_START = 0,
    CHANNEL_LENGTH,
    CHANNEL_LOOP_START,
    CHANNEL_LOOP_LENGTH,
    CHANNEL_STAGED,
    CHANNEL_RATE = 8,
    CHANNEL_VOLUME,
    CHANNEL_PAN,
    CHANNEL_CONTROL,
    CHANNEL_POSITION,
    CHANNEL_FRACTION,
    CHANNEL_PENDING,
    CHANNEL_RESERVED,
    CHANNEL_CONTROL_REG = CHANNEL_CONTROL - CHANNEL_STAGED
};

enum channel_control {
    CHANNEL_PLAY = 1,
    CHANNEL_FORMAT_16 = 2,
    CHANNEL_IRQ = 4,
    CHANNEL_FILTER = 8
};

static const uint32_t CHANNEL_LIMITS[] = {
    CONS32_SOUND_RAM_BYTES - 1,
    CONS32_SOUND_RAM_BYTES,
    CONS32_SOUND_RAM_BYTES,
    CONS32_SOUND_RAM_BYTES,
    0x80000,
    255,
    255,
    15,
};

static uint32_t channel_index(uint32_t channel)
{
    return SOUND_CHANNEL_BASE + channel * SOUND_CHANNEL_WORDS;
}

static uint32_t channel_register(uint32_t index, uint32_t reg)
{
    /* The guest sees the staged sample set followed by live controls and position. */
    return index + reg + CHANNEL_STAGED;
}

bool sound_channel_word_valid(uint32_t reg, uint32_t value)
{
    return reg <= CHANNEL_CONTROL_REG && value <= CHANNEL_LIMITS[reg] &&
           (reg != CHANNEL_LOOP_LENGTH || value == 0 || value >= 8);
}

bool sound_channel_segment_valid(const uint32_t fields[4], uint32_t control)
{
    uint32_t start = fields[CHANNEL_START];
    uint32_t length = fields[CHANNEL_LENGTH];
    uint32_t loop_start = fields[CHANNEL_LOOP_START];
    uint32_t loop_length = fields[CHANNEL_LOOP_LENGTH];
    uint32_t width = (control & CHANNEL_FORMAT_16) ? 2 : 1;
    return start % width == 0 && start + width * length <= CONS32_SOUND_RAM_BYTES &&
           (loop_length == 0 || loop_start + loop_length <= length);
}

static bool set_valid(const uint8_t *state, uint32_t index, uint32_t control)
{
    uint32_t fields[4];
    for (uint32_t i = 0; i < 4; i++) {
        fields[i] = sound_read(state, index + i);
    }
    return sound_channel_segment_valid(fields, control);
}

static void copy_set(uint8_t *state, uint32_t destination, uint32_t source)
{
    for (uint32_t field = CHANNEL_START; field <= CHANNEL_LOOP_LENGTH; field++) {
        sound_write(state, destination + field, sound_read(state, source + field));
    }
}

uint32_t sound_channel_read(const uint8_t *state, uint32_t channel, uint32_t reg)
{
    return sound_read(state, channel_register(channel_index(channel), reg));
}

static bool write_control(uint8_t *state, uint32_t index, uint32_t value)
{
    uint32_t staged = index + CHANNEL_STAGED;
    if (value & CHANNEL_PLAY) {
        if (!set_valid(state, staged, value)) {
            return false;
        }
        sound_write(state, index + CHANNEL_POSITION, 0);
        sound_write(state, index + CHANNEL_FRACTION, 0);
        if (sound_read(state, staged + CHANNEL_LENGTH) == 0) {
            value &= ~(uint32_t)CHANNEL_PLAY;
        }
    }
    copy_set(state, index, staged);
    sound_write(state, index + CHANNEL_PENDING, 0);
    sound_write(state, index + CHANNEL_CONTROL, value);
    return true;
}

bool sound_channel_write(uint8_t *state, uint32_t channel, uint32_t reg, uint32_t value)
{
    if (!sound_channel_word_valid(reg, value)) {
        return false;
    }
    uint32_t index = channel_index(channel);
    if (reg == CHANNEL_CONTROL_REG) {
        return write_control(state, index, value);
    }
    sound_write(state, channel_register(index, reg), value);
    if (reg <= CHANNEL_LOOP_LENGTH) {
        if (sound_read(state, index + CHANNEL_CONTROL) & CHANNEL_PLAY) {
            sound_write(state, index + CHANNEL_PENDING, 1);
        } else {
            sound_write(state, index + reg, value);
        }
    }
    return true;
}

static uint32_t end_point(const uint8_t *state, uint32_t index)
{
    uint32_t loop_length = sound_read(state, index + CHANNEL_LOOP_LENGTH);
    if (loop_length != 0) {
        return sound_read(state, index + CHANNEL_LOOP_START) + loop_length;
    }
    return sound_read(state, index + CHANNEL_LENGTH);
}

static void stop_at_end(uint8_t *state, uint32_t index, uint32_t length, uint32_t control)
{
    sound_write(state, index + CHANNEL_POSITION, length);
    sound_write(state, index + CHANNEL_FRACTION, 0);
    sound_write(state, index + CHANNEL_CONTROL, control & ~(uint32_t)CHANNEL_PLAY);
}

static void channel_end(uint8_t *state, uint32_t index, uint32_t overshoot, uint32_t control)
{
    uint32_t staged = index + CHANNEL_STAGED;
    if (sound_read(state, index + CHANNEL_PENDING)) {
        sound_write(state, index + CHANNEL_PENDING, 0);
        if (set_valid(state, staged, control)) {
            copy_set(state, index, staged);
            uint32_t end = end_point(state, index);
            if (overshoot < end) {
                sound_write(state, index + CHANNEL_POSITION, overshoot);
            } else {
                /* A short or empty replacement can already be exhausted at this boundary. */
                stop_at_end(state, index, end, control);
            }
            return;
        }
        copy_set(state, staged, index);
    }
    uint32_t loop_length = sound_read(state, index + CHANNEL_LOOP_LENGTH);
    if (loop_length != 0) {
        uint32_t loop_start = sound_read(state, index + CHANNEL_LOOP_START);
        sound_write(state, index + CHANNEL_POSITION, loop_start + overshoot % loop_length);
    } else {
        stop_at_end(state, index, sound_read(state, index + CHANNEL_LENGTH), control);
    }
}

static int32_t sample_point(const uint8_t *state, uint32_t index, uint32_t position,
                            uint32_t control)
{
    uint32_t start = sound_read(state, index + CHANNEL_START);
    if (control & CHANNEL_FORMAT_16) {
        uint32_t address = start + 2 * position;
        uint32_t bits =
            sound_sram_byte(state, address) | (uint32_t)sound_sram_byte(state, address + 1) << 8;
        return sound_signed_i16(bits);
    }
    return sound_signed_i16((uint32_t)sound_sram_byte(state, start + position) << 8);
}

static bool mix_channel(uint8_t *state, uint32_t index, SoundMix *mix)
{
    uint32_t control = sound_read(state, index + CHANNEL_CONTROL);
    if (!(control & CHANNEL_PLAY)) {
        return false;
    }

    uint32_t position = sound_read(state, index + CHANNEL_POSITION);
    int32_t amplitude = sample_point(state, index, position, control);
    int32_t volume = (int32_t)sound_read(state, index + CHANNEL_VOLUME);
    sound_mix_add(mix, sound_asr(amplitude * volume, 8), sound_read(state, index + CHANNEL_PAN),
                  (control & CHANNEL_FILTER) != 0);

    uint32_t step =
        sound_read(state, index + CHANNEL_FRACTION) + sound_read(state, index + CHANNEL_RATE);
    position += step >> 16;
    sound_write(state, index + CHANNEL_FRACTION, step & 0xffffu);
    uint32_t end = end_point(state, index);
    if (position < end) {
        sound_write(state, index + CHANNEL_POSITION, position);
        return false;
    }
    channel_end(state, index, position - end, control);
    return (control & CHANNEL_IRQ) != 0;
}

uint32_t sound_channel_frame(uint8_t *state, SoundMix *mix)
{
    uint32_t events = 0;
    for (uint32_t channel = 0; channel < CONS32_SOUND_CHANNEL_COUNT; channel++) {
        if (mix_channel(state, channel_index(channel), mix)) {
            events |= UINT32_C(1) << channel;
        }
    }
    return events;
}

static bool channel_valid(const uint8_t *state, uint32_t index)
{
    for (uint32_t reg = CHANNEL_START; reg <= CHANNEL_LOOP_LENGTH; reg++) {
        if (!sound_channel_word_valid(reg, sound_read(state, index + reg))) {
            return false;
        }
    }
    for (uint32_t reg = CHANNEL_START; reg <= CHANNEL_CONTROL_REG; reg++) {
        if (!sound_channel_word_valid(reg, sound_read(state, channel_register(index, reg)))) {
            return false;
        }
    }

    uint32_t position = sound_read(state, index + CHANNEL_POSITION);
    uint32_t pending = sound_read(state, index + CHANNEL_PENDING);
    uint32_t control = sound_read(state, index + CHANNEL_CONTROL);
    bool playing = (control & CHANNEL_PLAY) != 0;
    if (position > CONS32_SOUND_RAM_BYTES ||
        sound_read(state, index + CHANNEL_FRACTION) > 0xffffu || pending > 1 ||
        (pending != 0 && !playing) || sound_read(state, index + CHANNEL_RESERVED) != 0) {
        return false;
    }
    if (pending == 0) {
        for (uint32_t reg = CHANNEL_START; reg <= CHANNEL_LOOP_LENGTH; reg++) {
            if (sound_read(state, index + reg) != sound_read(state, channel_register(index, reg))) {
                return false;
            }
        }
    }
    /* Staged registers can be individually valid but incomplete between guest writes. */
    return !playing || (set_valid(state, index, control) && position < end_point(state, index));
}

uint32_t sound_channel_valid(const uint8_t *state)
{
    for (uint32_t channel = 0; channel < CONS32_SOUND_CHANNEL_COUNT; channel++) {
        if (!channel_valid(state, channel_index(channel))) {
            return 0;
        }
    }
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
