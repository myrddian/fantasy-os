/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TRANSFER_TEST_H
#define CONS32_GFX2_TRANSFER_TEST_H

#include "gfx2_list_test.h"

/* Surfaces, the frame descriptor and transfer commands for the transfer suites. */

#define SIZE(width, height) ((uint32_t)(height) << 16 | (uint32_t)(width))
#define XY(x, y) ((uint32_t)(y) << 16 | (uint32_t)(x))

enum { LOAD = 0x30, STORE, MOVE, COPY, KEY, FILL, EXPAND, LINE };

/* Word 3 of a valid 8 bpp surface: its space in bits 6:4 and its display role in bits 14:12. */
#define SURFACE_VRAM UINT32_C(0x80000003)
#define SURFACE_INPUT UINT32_C(0x80000013)
#define SURFACE_MAP UINT32_C(0x80000023)
#define SURFACE_OUTPUT0 UINT32_C(0x80000033)
#define SURFACE_OUTPUT1 UINT32_C(0x80000043)
#define SURFACE_ROLE(role) (SURFACE_VRAM | (uint32_t)(role) << 12)

typedef struct {
    uint32_t opcode, source, destination, src_xy, dst_xy, size, color, mode;
} Transfer;

static inline void put_surface(uint8_t *state, uint32_t slot, uint32_t base, uint32_t size,
                               uint32_t stride, uint32_t word3)
{
    gfx2_put_slot(state, slot, 0, base);
    gfx2_put_slot(state, slot, 1, size);
    gfx2_put_slot(state, slot, 2, stride);
    gfx2_put_slot(state, slot, 3, word3);
}

/* The reset page addresses with the given pair flags. */
static inline void put_frame_flags(uint8_t *state, uint32_t flags)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_put_slot(state, 0, word, pages[word]);
    }
    gfx2_put_slot(state, 0, 4, SIZE(640, 480));
    gfx2_put_slot(state, 0, 5, flags);
}

/* Both display pairs valid at the reset page addresses. */
static inline void put_frame(uint8_t *state)
{
    put_frame_flags(state, 3);
}

/* The transfer's descriptor in a free slot and its command at a list index. */
static inline void put_transfer_at(uint8_t *state, uint32_t index, uint32_t slot,
                                   const Transfer *transfer)
{
    gfx2_put_slot(state, slot, 0, transfer->source);
    gfx2_put_slot(state, slot, 1, transfer->destination);
    gfx2_put_slot(state, slot, 2, transfer->src_xy);
    gfx2_put_slot(state, slot, 3, transfer->dst_xy);
    gfx2_put_slot(state, slot, 6, transfer->size);
    gfx2_put_slot(state, slot, 7, transfer->color);
    gfx2_put_slot(state, slot, 8, transfer->mode);
    gfx2_put_list(state, index, transfer->opcode << 24 | slot);
}

/* Slot 32 and list index 0: the transfer, then END. */
static inline void put_transfer(uint8_t *state, const Transfer *transfer)
{
    put_transfer_at(state, 0, 32, transfer);
}

/* The TRAM spaces of a minimum-size machine, which lie in this order below VRAM. */
static inline uint8_t *gfx2_tram_input(uint8_t *state)
{
    return state + CONS32_DEVICE_V2_BASE_BYTES;
}

static inline uint8_t *gfx2_tram_map(uint8_t *state)
{
    return gfx2_tram_input(state) + GFX2_MIN_INPUT;
}

static inline uint8_t *gfx2_tram_output(uint8_t *state, uint32_t buffer)
{
    return gfx2_tram_map(state) + GFX2_MIN_MAP + buffer * GFX2_MIN_OUTPUT;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
