/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SOUND_TEST_H
#define CONS32_SOUND_TEST_H

#include "cons32_devices.h"

#undef NDEBUG
#include <assert.h>

#define SOUND_BASE UINT32_C(0xf005b000)
#define SRAM_ADDR (SOUND_BASE + 0x00)
#define SRAM_DATA (SOUND_BASE + 0x04)
#define MASTER_VOLUME (SOUND_BASE + 0x08)
#define SOUND_STATUS_REG (SOUND_BASE + 0x0c)
#define FILTER_CUTOFF (SOUND_BASE + 0x10)
#define FILTER_RESONANCE (SOUND_BASE + 0x14)
#define FILTER_MODE (SOUND_BASE + 0x18)
#define CHANNEL(n) (SOUND_BASE + 0x100 + 0x40 * (n))
#define VOICE(n) (SOUND_BASE + 0x400 + 0x40 * (n))
#define IRQ_PENDING_REG UINT32_C(0xf005a000)
#define IRQ_ENABLE_REG UINT32_C(0xf005a004)
#define IRQ_ACK_REG UINT32_C(0xf005a008)
#define SOUND_IRQ UINT32_C(0x20)
#define FAILURE (CONS32_BUS_READY | CONS32_BUS_ERROR)

enum sound_test_channel {
    CH_START = 0x00,
    CH_LENGTH = 0x04,
    CH_LOOP_START = 0x08,
    CH_LOOP_LENGTH = 0x0c,
    CH_RATE = 0x10,
    CH_VOLUME = 0x14,
    CH_PAN = 0x18,
    CH_CONTROL = 0x1c,
    CH_POSITION = 0x20,
    CH_PLAY = 0x01,
    CH_PCM16 = 0x02,
    CH_IRQ = 0x04,
    CH_FILTER = 0x08
};

enum sound_test_voice {
    V_FREQ = 0x00,
    V_PULSE_WIDTH = 0x04,
    V_CONTROL = 0x08,
    V_ATTACK_DECAY = 0x0c,
    V_SUSTAIN_RELEASE = 0x10,
    V_VOLUME = 0x14,
    V_PAN = 0x18,
    V_ROUTE = 0x1c,
    V_ENV = 0x20,
    V_OSC = 0x24,
    V_GATE = 0x01,
    V_SYNC = 0x02,
    V_RING = 0x04,
    V_TEST = 0x08,
    V_TRIANGLE = 0x10,
    V_SAW = 0x20,
    V_PULSE = 0x40,
    V_NOISE = 0x80
};

typedef struct {
    int16_t left;
    int16_t right;
} StereoFrame;

static inline uint64_t read_word(uint8_t *state, uint32_t address)
{
    return cons32_devices_bus(state, CONS32_BUS_READ, address, 0, 15);
}

static inline uint64_t write_word(uint8_t *state, uint32_t address, uint32_t value)
{
    return cons32_devices_bus(state, CONS32_BUS_WRITE, address, value, 15);
}

static inline void expect_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(read_word(state, address) == (CONS32_BUS_READY | value));
}

static inline void set_word(uint8_t *state, uint32_t address, uint32_t value)
{
    assert(write_word(state, address, value) == CONS32_BUS_READY);
}

static inline void tick(uint8_t *state, uint32_t clocks)
{
    for (uint32_t i = 0; i < clocks; i++) {
        cons32_devices_tick(state);
    }
}

/* Clock number of frame n, counted from reset. */
static inline uint32_t frame_clock(uint32_t n)
{
    return (uint32_t)((UINT64_C(16000000) * n + 44099) / 44100);
}

static inline void tick_frames(uint8_t *state, uint32_t first, uint32_t count)
{
    tick(state, frame_clock(first + count) - frame_clock(first));
}

/* Use with an empty ring. Reveal and consume exactly the next frame. */
static inline StereoFrame next_frame(uint8_t *state)
{
    int16_t pcm[2];
    for (uint32_t edge = 0; edge < 363; edge++) {
        cons32_devices_tick(state);
        if (cons32_audio_read(state, pcm, 1) == 1) {
            return (StereoFrame){pcm[0], pcm[1]};
        }
    }
    assert(0 && "expected a frame within 363 edges");
    return (StereoFrame){0, 0};
}

static inline void expect_frame(uint8_t *state, int16_t left, int16_t right)
{
    StereoFrame actual = next_frame(state);
    assert(actual.left == left && actual.right == right);
}

/* The snapshot's sound words start after the 64-word peripheral register block. */
static inline uint8_t *snapshot_sound_word(uint8_t *state, uint32_t word)
{
    return state + CONS32_FONT_OFFSET + CONS32_FONT_BYTES + 256 + 4 * word;
}

static inline uint32_t snapshot_read_word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void snapshot_write_word(uint8_t *p, uint32_t value)
{
    for (uint32_t lane = 0; lane < 4; lane++) {
        p[lane] = (uint8_t)(value >> (8 * lane));
    }
}

void test_sound_output(uint8_t *state);
void test_sound_channels(uint8_t *state);
void test_sound_voices(uint8_t *state);
void test_sound_envelopes(uint8_t *state);
void test_sound_filter(uint8_t *state);
void test_sound_irq(uint8_t *state);
void test_sound_validation(uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
