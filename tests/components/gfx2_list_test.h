/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_LIST_TEST_H
#define CONS32_GFX2_LIST_TEST_H

#include "gfx2_test.h"

/* Command lists through the bus: the working banks, COMMIT and a frame run. */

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

/* Writes COMMIT on an edge, runs that edge and the whole copy window, and returns COMMIT_RESULT. */
static inline uint32_t gfx2_commit(uint8_t *state)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x30c, 1) == CONS32_BUS_READY);
    gfx2_ticks(state, 1 + GFX2_COPY_EDGES);
    return gfx2_reg(state, 0x314);
}

/* Sets ONCE, clears STOP and runs through the next vertical blank, where a frame starts. */
static inline void gfx2_run_frame(uint8_t *state)
{
    assert(gfx2_write(state, GFX2_PAGE + 0x304, 2) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
