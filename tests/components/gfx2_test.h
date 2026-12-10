/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TEST_H
#define CONS32_GFX2_TEST_H

#include "cons32_devices.h"

#include <assert.h>
#include <stdlib.h>

#define GFX2_MIN_INPUT UINT32_C(65536)
#define GFX2_MIN_MAP UINT32_C(16384)
#define GFX2_MIN_OUTPUT UINT32_C(32768)
#define GFX2_MIN_VRAM UINT32_C(16777216)
#define GFX2_MIN_BYTES UINT32_C(53095296)

/* A reset V2 machine with the guaranteed minimum sizes. */
static inline uint8_t *gfx2_machine(void)
{
    uint8_t *state = calloc(GFX2_MIN_BYTES, 1);
    assert(state != NULL);
    uint32_t bytes = cons32_devices_configure(state, GFX2_MIN_BYTES, CONS32_GRAPHICS_V2,
                                              GFX2_MIN_INPUT, GFX2_MIN_MAP, GFX2_MIN_OUTPUT,
                                              GFX2_MIN_VRAM);
    assert(bytes == GFX2_MIN_BYTES);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    return state;
}

static inline uint32_t gfx2_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static inline void gfx2_le_put(uint8_t *bytes, uint32_t value)
{
    for (uint32_t lane = 0; lane < 4; lane++) {
        bytes[lane] = (uint8_t)(value >> (8 * lane));
    }
}

/* Payload v11 word blocks: video words, extension words and Graphics V2 words. */
static inline uint8_t *gfx2_video_word(uint8_t *state, uint32_t word)
{
    return state + CONS32_V2_VIDEO_OFFSET + 4 * word;
}

static inline uint8_t *gfx2_extension_word(uint8_t *state, uint32_t word)
{
    return state + CONS32_V2_EXTENSION_OFFSET + 4 * word;
}

static inline uint8_t *gfx2_gfx_word(uint8_t *state, uint32_t word)
{
    return state + CONS32_V2_GFX_WORDS_OFFSET + 4 * word;
}

static inline uint8_t *gfx2_vram(uint8_t *state)
{
    return state + CONS32_DEVICE_V2_BASE_BYTES + GFX2_MIN_INPUT + GFX2_MIN_MAP +
           2 * GFX2_MIN_OUTPUT;
}

/* One bus access in the given profile. The graphics window takes its one wait edge. */
static inline uint64_t gfx2_bus(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                                uint32_t lanes, uint32_t profile)
{
    if (address < CONS32_GFX_BASE) {
        return cons32_devices_bus_profile(state, command, address, data, lanes, profile);
    }
    return cons32_video_bus_profile(state, command, address, data, lanes, 1, profile);
}

static inline uint64_t gfx2_read(uint8_t *state, uint32_t address)
{
    return gfx2_bus(state, CONS32_BUS_READ, address, 0, 15, CONS32_BUS_PROFILE_V5_1);
}

static inline uint64_t gfx2_write(uint8_t *state, uint32_t address, uint32_t data)
{
    return gfx2_bus(state, CONS32_BUS_WRITE, address, data, 15, CONS32_BUS_PROFILE_V5_1);
}

static inline uint64_t gfx2_refusal(uint32_t kind)
{
    return CONS32_BUS_READY | CONS32_BUS_REFUSED | ((uint64_t)kind << CONS32_BUS_REFUSAL_SHIFT);
}

#define GFX2_ERROR (CONS32_BUS_READY | CONS32_BUS_ERROR)

#define GFX2_PAGE UINT32_C(0xf005c000)
#define GFX2_LIST_BANK UINT32_C(0xf0264000)
#define GFX2_DESCRIPTOR_BANK UINT32_C(0xf0260000)
#define GFX2_IRQ_PENDING UINT32_C(0xf005a000)
#define GFX2_VBLANK_EDGES UINT32_C(266667)
#define GFX2_COPY_EDGES UINT32_C(5120)

/* A working-bank write, presented until its wait edges are over (one, or two in a copy window). */
static inline void gfx2_bank_put(uint8_t *state, uint32_t address, uint32_t value)
{
    uint64_t reply = 0;
    for (uint32_t waited = 0; waited < 4 && reply == 0; waited++) {
        reply = cons32_video_bus(state, CONS32_BUS_WRITE, address, value, 15, waited);
    }
    assert(reply == CONS32_BUS_READY);
}

static inline void gfx2_put_list(uint8_t *state, uint32_t index, uint32_t word)
{
    gfx2_bank_put(state, GFX2_LIST_BANK + 4 * index, word);
}

static inline void gfx2_put_slot(uint8_t *state, uint32_t slot, uint32_t word, uint32_t value)
{
    gfx2_bank_put(state, GFX2_DESCRIPTOR_BANK + 64 * slot + 4 * word, value);
}

static inline uint32_t gfx2_reg(uint8_t *state, uint32_t offset)
{
    uint64_t reply = gfx2_read(state, GFX2_PAGE + offset);
    assert((reply & ~UINT64_C(0xffffffff)) == CONS32_BUS_READY);
    return (uint32_t)reply;
}

static inline void gfx2_ticks(uint8_t *state, uint32_t edges)
{
    for (uint32_t edge = 0; edge < edges; edge++) {
        cons32_devices_tick(state);
    }
}

/* Writes COMMIT on an edge, runs that edge and the whole copy window, and returns COMMIT_RESULT. */
static inline uint32_t gfx2_commit(uint8_t *state)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, 1 + GFX2_COPY_EDGES);
    return gfx2_reg(state, 0x314);
}

/* The commit state, GFX_STATUS bits 5:4, and the frame state, bits 1:0. */
static inline uint32_t gfx2_commit_state(uint8_t *state)
{
    return (gfx2_reg(state, 0x308) >> 4) & 3;
}

static inline uint32_t gfx2_frame_state(uint8_t *state)
{
    return gfx2_reg(state, 0x308) & 3;
}

/* The edges until the next vertical blank: a tick count that ends on a vertical-blank edge. */
static inline uint32_t gfx2_edges_to_vblank(const uint8_t *state)
{
    uint32_t accumulator = gfx2_le(state + CONS32_V2_VIDEO_OFFSET + 4 * 25);
    return (16000000 - accumulator + 59) / 60;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
