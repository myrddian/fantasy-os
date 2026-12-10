/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_DRAW_TEST_H
#define CONS32_GFX2_DRAW_TEST_H

#include "gfx2_transfer_test.h"

#include "../../hardware/devices/gfx2_cp.h"

#include <string.h>

/* A set for the DRAW and DRAWD suites, built once and either committed through the bus or walked
 * without memory. By default slot 1 is the band target, a VRAM surface 16 x 8 at 00300000, and
 * slot 32 holds the backdrop program LDI R0, 7 / OUT R0. */

#define COMMIT_COST 0x318
#define FRAME_COST 0x328
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)
#define TARGET_BASE UINT32_C(0x00300000)
#define DRAW_LIST_WORDS 64

#define PROG_BACKDROP UINT32_C(0x11000120)
#define BANDS1 UINT32_C(0x22010001)
#define ENDB UINT32_C(0x23000000)
#define DRAW UINT32_C(0x20020000)
#define FENCE UINT32_C(0x40000000)
#define SURF(binding, slot) (UINT32_C(0x10000000) | (uint32_t)(slot) << 8 | (uint32_t)(binding))

enum { ENCODING = 1, DESCRIPTOR = 5, COST = 8, STATE = 9 };

typedef struct {
    uint32_t list[DRAW_LIST_WORDS];
    uint32_t words;
    uint32_t slot[256][GFX2_SLOT_WORDS];
} DrawSet;

static inline void draw_set_surface(DrawSet *set, uint32_t slot, uint32_t base, uint32_t size,
                                    uint32_t stride, uint32_t word3)
{
    set->slot[slot][0] = base;
    set->slot[slot][1] = size;
    set->slot[slot][2] = stride;
    set->slot[slot][3] = word3;
}

/* Program word j goes to slot first + j / 8, words 2 x (j mod 8) and the next. */
static inline void draw_set_program(DrawSet *set, uint32_t first, const uint32_t *words,
                                    uint32_t count)
{
    for (uint32_t j = 0; j < count; j++) {
        set->slot[first + j / 8][2 * (j % 8)] = words[2 * j];
        set->slot[first + j / 8][2 * (j % 8) + 1] = words[2 * j + 1];
    }
}

static inline void draw_set_list(DrawSet *set, const uint32_t *list, uint32_t words)
{
    assert(words <= DRAW_LIST_WORDS);
    memset(set->list, 0, sizeof set->list);
    memcpy(set->list, list, 4 * words);
    set->words = words;
}

static inline void draw_set_reset(DrawSet *set)
{
    static const uint32_t backdrop[4] = {0x00000000, 0x4C080007, 0x00000000, 0x5C000000};
    memset(set, 0, sizeof *set);
    draw_set_surface(set, 1, TARGET_BASE, SIZE(16, 8), 16, SURFACE_VRAM);
    draw_set_program(set, 32, backdrop, 2);
}

/* Writes the list and every nonzero descriptor word into a machine's working banks. */
static inline void draw_set_put(const DrawSet *set, uint8_t *state)
{
    for (uint32_t i = 0; i < set->words; i++) {
        gfx2_put_list(state, i, set->list[i]);
    }
    for (uint32_t slot = 0; slot < 256; slot++) {
        for (uint32_t word = 0; word < GFX2_SLOT_WORDS; word++) {
            if (set->slot[slot][word] != 0) {
                gfx2_put_slot(state, slot, word, set->slot[slot][word]);
            }
        }
    }
}

/* Commits the set on a fresh machine and returns COMMIT_RESULT; *cost receives COMMIT_COST when
 * given. When run is set the frame is run too, and its FRAME_COST must equal COMMIT_COST. */
static inline uint32_t draw_set_commit(const DrawSet *set, uint32_t *cost, bool run)
{
    uint8_t *state = gfx2_machine();
    draw_set_put(set, state);
    uint32_t result = gfx2_commit(state);
    uint32_t committed = gfx2_reg(state, COMMIT_COST);
    if (cost != NULL) {
        *cost = committed;
    }
    if (run) {
        gfx2_run_frame(state);
        assert(gfx2_reg(state, FRAME_COST) == committed);
        assert(cons32_devices_valid(state) == 1);
    }
    gfx2_free(state);
    return result;
}

/* The COMMIT_COST of a set the commit accepts. */
static inline uint32_t draw_set_cost(const DrawSet *set)
{
    uint32_t cost = 0;
    assert(draw_set_commit(set, &cost, false) == 0);
    return cost;
}

/* The set as the bytes of a list bank and a descriptor bank, which stay alive until the next
 * call. */
static inline const uint8_t *draw_set_bytes(const DrawSet *set)
{
    static uint8_t bytes[CONS32_V2_SET_BYTES];
    memset(bytes, 0, sizeof bytes);
    for (uint32_t i = 0; i < set->words; i++) {
        gfx2_le_put(bytes + 4 * i, set->list[i]);
    }
    for (uint32_t slot = 0; slot < 256; slot++) {
        for (uint32_t word = 0; word < GFX2_SLOT_WORDS; word++) {
            uint8_t *at = bytes + CONS32_V2_LIST_BYTES + 4 * (GFX2_SLOT_WORDS * slot + word);
            gfx2_le_put(at, set->slot[slot][word]);
        }
    }
    return bytes;
}

/* Walks the set without memory, leaving the CP in *cp; the set's bytes stay alive for it. */
static inline uint32_t draw_set_walk(const DrawSet *set, Gfx2Cp *cp)
{
    gfx2_cp_reset(cp, draw_set_bytes(set));
    uint8_t *state = gfx2_machine();
    uint32_t index;
    uint32_t code = gfx2_walk(cp, state, &index);
    gfx2_free(state);
    return code;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
