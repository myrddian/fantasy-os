/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

/* The frame, commit and set invariants of format v19 (Restore: Frame, Sets, Commit). The model
 * never reaches a state that breaks them, and the frame model relies on them: a RUNNING frame
 * always has edges left, and every set it starts validates. */

static bool set_zero(const uint8_t *set)
{
    for (uint32_t i = 0; i < CONS32_V2_SET_BYTES; i++) {
        if (set[i] != 0) {
            return false;
        }
    }
    return true;
}

static bool set_cost(const uint8_t *state, enum gfx2_role role, uint32_t *cost)
{
    uint32_t index = 0;
    const uint8_t *set = state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES * (uint32_t)role;
    return gfx2_validate(set, state, cost, &index) == GFX2_VALID;
}

/* FRAME_REMAINING is 1 to FRAME_COST while RUNNING and 0 otherwise. While RUNNING or COMPLETE,
 * FRAME_COST is the active set's pre-pass cost; otherwise it is that cost or 0. */
static bool frame_valid(const uint8_t *state, uint32_t active_cost)
{
    uint32_t frame = gfx2_word(state, GFX2_FRAME_STATE);
    uint32_t cost = gfx2_word(state, GFX2_FRAME_COST);
    uint32_t remaining = gfx2_word(state, GFX2_FRAME_REMAINING);
    uint32_t in_flight = gfx2_word(state, GFX2_FRAME_STARTED) - gfx2_word(state, GFX2_FRAME_PUBLISHED);
    if (frame == GFX2_FRAME_IDLE) {
        return remaining == 0 && in_flight == 0 && (cost == 0 || cost == active_cost);
    }
    if (in_flight != 1 || cost != active_cost) {
        return false;
    }
    return frame == GFX2_FRAME_RUNNING ? remaining >= 1 && remaining <= cost : remaining == 0;
}

/* A copy-window distance or a release mark needs a VALIDATING commit. VALIDATING with distance
 * 0 is the state between a COMMIT's bus transaction and the tick of its edge. A PENDING set
 * validates with COMMIT_COST and a zero result; NONE and REFUSED hold a zero pending set. */
static bool commit_valid(const uint8_t *state)
{
    uint32_t commit = gfx2_word(state, GFX2_COMMIT_STATE);
    bool validating = commit == GFX2_COMMIT_VALIDATING;
    if (!validating && (gfx2_word(state, GFX2_COPY_WINDOW) != 0 ||
                        gfx2_word(state, GFX2_RELEASE_IN_WINDOW) != 0)) {
        return false;
    }
    const uint8_t *pending = state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES;
    if (commit == GFX2_COMMIT_NONE || commit == GFX2_COMMIT_REFUSED) {
        uint32_t code = gfx2_word(state, GFX2_COMMIT_RESULT) & 0xffu;
        return set_zero(pending) && (commit == GFX2_COMMIT_NONE || (code >= 1 && code <= 9));
    }
    if (commit == GFX2_COMMIT_PENDING) {
        uint32_t cost = 0;
        return set_cost(state, GFX2_PENDING, &cost) && gfx2_word(state, GFX2_COMMIT_RESULT) == 0 &&
               gfx2_word(state, GFX2_COMMIT_COST) == cost;
    }
    return true;
}

/* Between edges, as a snapshot is taken, a VALIDATING commit has a distance of 1 to 5,120 and
 * the next drain is at most UPLOAD_DRAIN_EDGES away (format v19). Distance 0 exists only between
 * a COMMIT's bus transaction and its tick, and a drain distance of 3 only between a push into an
 * empty FIFO and its tick. */
bool gfx2_between_edges_valid(const uint8_t *state)
{
    return (gfx2_word(state, GFX2_COMMIT_STATE) != GFX2_COMMIT_VALIDATING ||
            gfx2_word(state, GFX2_COPY_WINDOW) != 0) &&
           gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN) <= GFX2_UPLOAD_DRAIN_EDGES;
}

bool gfx2_state_valid(const uint8_t *state)
{
    uint32_t active_cost = 0;
    return set_cost(state, GFX2_ACTIVE, &active_cost) && frame_valid(state, active_cost) &&
           commit_valid(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
