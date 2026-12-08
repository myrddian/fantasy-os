/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sound_internal.h"

enum sound_register_offset {
    SRAM_ADDR = 0,
    SRAM_DATA = 4,
    MASTER = 8,
    STATUS = 12,
    CUTOFF = 16,
    RESONANCE = 20,
    FILTER_MODE = 24,
    CHANNEL = 0x100,
    VOICE = 0x400,
    BANK_STRIDE = 0x40
};

static bool in_bank(uint32_t offset, uint32_t base, uint32_t count, uint32_t last_register)
{
    return offset >= base && offset < base + count * BANK_STRIDE &&
           offset % BANK_STRIDE <= last_register;
}

bool sound_register_mapped(uint32_t offset)
{
    return !(offset & 3u) &&
           (offset <= FILTER_MODE ||
            in_bank(offset, CHANNEL, CONS32_SOUND_CHANNEL_COUNT, 0x20) ||
            in_bank(offset, VOICE, CONS32_SOUND_VOICE_COUNT, 0x24));
}

static uint64_t sound_read_register(const uint8_t *state, uint32_t offset)
{
    if (offset & 3u) {
        return BUS_FAILURE;
    }
    switch (offset) {
    case SRAM_ADDR:
        return CONS32_BUS_READY | sound_read(state, SOUND_SRAM_ADDR);
    case SRAM_DATA:
        return CONS32_BUS_READY |
               le_read(state + SOUND_RAM_OFFSET + sound_read(state, SOUND_SRAM_ADDR));
    case MASTER:
    case STATUS:
    case CUTOFF:
    case RESONANCE:
    case FILTER_MODE:
        return CONS32_BUS_READY | sound_read(state, offset / 4 - 1);
    default:
        break;
    }
    uint32_t reg = offset % BANK_STRIDE / 4;
    if (in_bank(offset, CHANNEL, CONS32_SOUND_CHANNEL_COUNT, 0x20)) {
        return CONS32_BUS_READY | sound_channel_read(state, (offset - CHANNEL) / BANK_STRIDE, reg);
    }
    if (in_bank(offset, VOICE, CONS32_SOUND_VOICE_COUNT, 0x24)) {
        return CONS32_BUS_READY | sound_voice_read(state, (offset - VOICE) / BANK_STRIDE, reg);
    }
    return BUS_FAILURE;
}

static bool sample_word_address(uint32_t address)
{
    return !(address & 3u) && address <= CONS32_SOUND_RAM_BYTES - 4;
}

static void advance_sample_address(uint8_t *state)
{
    uint32_t address = sound_read(state, SOUND_SRAM_ADDR);
    sound_write(state, SOUND_SRAM_ADDR, (address + 4) % CONS32_SOUND_RAM_BYTES);
}

static bool sound_write_global(uint8_t *state, uint32_t offset, uint32_t data)
{
    switch (offset) {
    case SRAM_ADDR:
        if (!sample_word_address(data)) {
            return false;
        }
        sound_write(state, SOUND_SRAM_ADDR, data);
        return true;
    case SRAM_DATA:
        le_write(state + SOUND_RAM_OFFSET + sound_read(state, SOUND_SRAM_ADDR), data);
        advance_sample_address(state);
        return true;
    case MASTER:
        sound_write(state, SOUND_MASTER, data & 0xffffu);
        return true;
    case STATUS:
        sound_write(state, SOUND_STATUS, sound_read(state, SOUND_STATUS) & ~data);
        return true;
    case CUTOFF:
    case RESONANCE:
    case FILTER_MODE: {
        uint32_t limit = offset == CUTOFF ? 2047 : offset == RESONANCE ? 15 : 7;
        if (data > limit) {
            return false;
        }
        sound_write(state, offset / 4 - 1, data);
        return true;
    }
    default:
        return false;
    }
}

uint64_t sound_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data)
{
    if (!write) {
        uint64_t result = sound_read_register(state, offset);
        if (offset == SRAM_DATA) {
            advance_sample_address(state);
        }
        return result;
    }
    if (offset & 3u) {
        return BUS_FAILURE;
    }
    bool accepted;
    uint32_t reg = offset % BANK_STRIDE / 4;
    if (offset <= FILTER_MODE) {
        accepted = sound_write_global(state, offset, data);
    } else if (in_bank(offset, CHANNEL, CONS32_SOUND_CHANNEL_COUNT, 0x1c)) {
        accepted = sound_channel_write(state, (offset - CHANNEL) / BANK_STRIDE, reg, data);
    } else if (in_bank(offset, VOICE, CONS32_SOUND_VOICE_COUNT, 0x1c)) {
        accepted = sound_voice_write(state, (offset - VOICE) / BANK_STRIDE, reg, data);
    } else {
        return sound_register_mapped(offset) ? BUS_REFUSAL(DIRECTION) : BUS_FAILURE;
    }
    return accepted ? CONS32_BUS_READY : BUS_REFUSAL(VALUE);
}

uint32_t cons32_sound_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    uint64_t result = sound_read_register(state, offset);
    if (result & CONS32_BUS_ERROR) {
        return 0;
    }
    *value = (uint32_t)result;
    return 1;
}

void sound_reset(uint8_t *state)
{
    for (uint32_t offset = SOUND_STATE_OFFSET; offset < SOUND_RAM_OFFSET; offset++) {
        state[offset] = 0;
    }
    sound_write(state, SOUND_MASTER, 0xffffu);
    for (uint32_t voice = 0; voice < CONS32_SOUND_VOICE_COUNT; voice++) {
        sound_write(state, sound_voice_index(voice) + VOICE_LFSR, SOUND_LFSR_MASK);
    }
}

uint32_t sound_valid(const uint8_t *state)
{
    if (!sample_word_address(sound_read(state, SOUND_SRAM_ADDR)) ||
        sound_read(state, SOUND_MASTER) > 0xffffu || sound_read(state, SOUND_STATUS) > 255 ||
        sound_read(state, SOUND_CUTOFF) > 2047 || sound_read(state, SOUND_RESONANCE) > 15 ||
        sound_read(state, SOUND_FILTER_MODE) > 7 ||
        sound_read(state, SOUND_ACCUMULATOR) >= SOUND_CLOCK_RATE ||
        sound_read(state, SOUND_RING_HEAD) >= CONS32_SAMPLE_CAPACITY ||
        sound_read(state, SOUND_RING_COUNT) > CONS32_SAMPLE_CAPACITY) {
        return 0;
    }
    for (uint32_t word = SOUND_FILTER_BAND + 1; word < SOUND_CHANNEL_BASE; word++) {
        if (sound_read(state, word) != 0) {
            return 0;
        }
    }
    return sound_filter_valid(state) && sound_channel_valid(state) && sound_voice_valid(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
