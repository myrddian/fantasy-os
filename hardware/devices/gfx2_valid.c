/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_extension_internal.h"
#include "video_internal.h"
#include "video_list_storage.h"

/* The payload v11 rules of snapshot format v19, Restore, "A V2 file", except the cross-checks
 * with the CPU block. The model never reaches a state that breaks them, and the frame model
 * relies on them: a RUNNING frame always has edges left, and every set it starts validates. */

static bool bytes_zero(const uint8_t *bytes, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        if (bytes[i] != 0) {
            return false;
        }
    }
    return true;
}

/* The pre-pass of a stored set (ruling H7: run at each validation, not cached). */
static bool set_cost(const uint8_t *state, enum gfx2_role role, uint32_t *cost)
{
    uint32_t index = 0;
    return gfx2_validate(gfx2_set_const(state, role), state, cost, &index) == GFX2_VALID;
}

/* Frame and Sets. GFX_CONTROL has only bits 1:0, the frame state is 0 to 2, and both front
 * indices and DEFERRED are 0 or 1. The active set passes the pre-pass. FRAME_REMAINING is 1 to
 * FRAME_COST while RUNNING and 0 otherwise. FRAME_STARTED − FRAME_PUBLISHED, modulo 2^32, is 0
 * while IDLE and 1 otherwise. While RUNNING or COMPLETE FRAME_COST is the active set's cost;
 * otherwise that cost or 0. */
bool gfx2_frame_valid(const uint8_t *state)
{
    uint32_t frame = gfx2_word(state, GFX2_FRAME_STATE);
    uint32_t active_cost = 0;
    if (gfx2_word(state, GFX2_CONTROL) > 3 || frame > GFX2_FRAME_COMPLETE ||
        gfx2_word(state, GFX2_DEFERRED) > 1 || gfx2_word(state, GFX2_RASTER_FRONT) > 1 ||
        gfx2_word(state, GFX2_SCENE_FRONT) > 1 || !set_cost(state, GFX2_ACTIVE, &active_cost)) {
        return false;
    }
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

/* Commit. The state is 0 to 3, the copy-window distance at most 5,120 and the release mark 0 or
 * 1. A distance or a mark needs a VALIDATING commit. VALIDATING with distance 0 is the state
 * between a COMMIT's bus transaction and the tick of its edge, which only
 * gfx2_between_edges_valid refuses. A PENDING set validates with COMMIT_COST and a zero result;
 * REFUSED holds a code of 1 to 9; NONE and REFUSED hold a zero pending set (ruling H5). */
bool gfx2_commit_valid(const uint8_t *state)
{
    uint32_t commit = gfx2_word(state, GFX2_COMMIT_STATE);
    uint32_t window = gfx2_word(state, GFX2_COPY_WINDOW);
    uint32_t release = gfx2_word(state, GFX2_RELEASE_IN_WINDOW);
    if (commit > GFX2_COMMIT_REFUSED || window > GFX2_BANK_COPY_EDGES || release > 1) {
        return false;
    }
    if (commit != GFX2_COMMIT_VALIDATING && (window != 0 || release != 0)) {
        return false;
    }
    if (commit == GFX2_COMMIT_NONE || commit == GFX2_COMMIT_REFUSED) {
        uint32_t code = gfx2_word(state, GFX2_COMMIT_RESULT) & 0xffu;
        return bytes_zero(gfx2_set_const(state, GFX2_PENDING), CONS32_V2_SET_BYTES) &&
               (commit == GFX2_COMMIT_NONE || (code >= 1 && code <= 9));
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

/* Video words that keep a meaning on a V2 machine (format v19, Video words). */
static bool video_word_kept(uint32_t word)
{
    return word == VIDEO_RASTER || (word >= VIDEO_PRESENT_CONTROL && word <= VIDEO_DISPLAY_KEY) ||
           word == VIDEO_ACCUMULATOR || word == VIDEO_FRAME ||
           (word >= VIDEO_GLYPH_CONTROL && word <= VIDEO_DISPLAY_GLYPH_ORIGIN);
}

static bool extension_word_kept(uint32_t word)
{
    return word == VIDEO_DISPLAY_COPPER_SELECT || word == VIDEO_DISPLAY_COPPER_EFFECTIVE ||
           word == VIDEO_DISPLAY_COPPER_ERROR;
}

/* Graphics V2 words 19, 25-31, 42-47 and 64-255 are reserved. */
static bool gfx2_word_reserved(uint32_t word)
{
    return word == 19 || (word >= 25 && word <= 31) || (word >= 42 && word <= 47) || word >= 64;
}

static bool retired_video_zero(const uint8_t *state)
{
    for (uint32_t word = 0; word < CONS32_VIDEO_WORDS; word++) {
        if (!video_word_kept(word) && video_read(state, (enum video_word)word) != 0) {
            return false;
        }
    }
    for (uint32_t word = 0; word <= VIDEO_EXTENSION_RESERVED; word++) {
        if (!extension_word_kept(word) &&
            video_extension_read(state, (enum video_extension_word)word) != 0) {
            return false;
        }
    }
    return true;
}

/* The legacy framebuffer, the retired video and extension words, the Blitter queue claim in the
 * sequencer suffix (words 264-269), the reserved Graphics V2 words, PENDING bit 7 (BLIT never
 * rises in peripherals v14) and bits 31:10 of PENDING and ENABLE are zero. */
bool gfx2_retired_zero(const uint8_t *state)
{
    if (!bytes_zero(state, CONS32_FRAME_BYTES) || !retired_video_zero(state)) {
        return false;
    }
    for (uint32_t word = VIDEO_LIST_QUEUE_CHANNEL; word <= VIDEO_LIST_QUEUE_ORPHAN; word++) {
        if (video_list_read(state, (enum video_list_word)word) != 0) {
            return false;
        }
    }
    for (uint32_t word = 0; word < CONS32_V2_GFX_WORDS; word++) {
        if (gfx2_word_reserved(word) && gfx2_word(state, word) != 0) {
            return false;
        }
    }
    uint32_t pending = reg_read(state, IRQ_PENDING);
    return (pending & (UINT32_C(1) << IRQ_BLIT)) == 0 && (pending & ~IRQ_V2_MASK) == 0 &&
           (reg_read(state, IRQ_ENABLE) & ~IRQ_V2_MASK) == 0;
}

/* A stored presentation, glyph or DISPLAY_COPPER value that a bus write would refuse is refused,
 * under the V1 payload's rules. Every region word is valid state (format v15). */
static bool kept_values_valid(const uint8_t *state)
{
    for (uint32_t word = 0; word < CONS32_VIDEO_WORDS; word++) {
        if (video_word_kept(word) &&
            !video_word_valid((enum video_word)word, video_read(state, (enum video_word)word))) {
            return false;
        }
    }
    return video_extension_read(state, VIDEO_DISPLAY_COPPER_SELECT) <= 3 &&
           video_copper_state_valid(state, true, true);
}

/* The most each word outside the frame and commit steps may hold; gfx2_upload_valid relies on the
 * upload limits. Counters may hold anything, and the reserved words are gfx2_retired_zero's. */
static uint32_t gfx2_word_limit(uint32_t word)
{
    switch (word) {
    case GFX2_UPLOAD_STATE:
        return 2;
    case GFX2_LONG_ACCESS:
        return 1;
    case GFX2_UPLOAD_RESULT:
        return 4;
    case GFX2_UPLOAD_NEXT_DRAIN:
        /* 3 only inside a push edge, before its tick (gfx2_between_edges_valid). */
        return GFX2_UPLOAD_DRAIN_EDGES + 1;
    default:
        return UINT32_MAX;
    }
}

static bool gfx2_words_in_range(const uint8_t *state)
{
    for (uint32_t word = 0; word < CONS32_V2_GFX_WORDS; word++) {
        if (gfx2_word(state, word) > gfx2_word_limit(word)) {
            return false;
        }
    }
    return true;
}

static bool page_valid(uint32_t address, uint32_t bytes, uint32_t vram)
{
    return (address & 3) == 0 && address <= vram - bytes;
}

/* Bindings: the four latched pages are word-aligned and inside VRAM; the scene size is 1-640 by
 * 1-480. */
static bool bindings_valid(const uint8_t *state)
{
    uint32_t vram = reg_read(state, VRAM_BYTES);
    return page_valid(gfx2_word(state, GFX2_RASTER_PAGE0), GFX2_RASTER_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_RASTER_PAGE1), GFX2_RASTER_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_SCENE_PAGE0), GFX2_SCENE_PAGE_BYTES, vram) &&
           page_valid(gfx2_word(state, GFX2_SCENE_PAGE1), GFX2_SCENE_PAGE_BYTES, vram) &&
           gfx2_scene_size_valid(gfx2_word(state, GFX2_SCENE_SIZE));
}

/* The cheap word checks run first, so a bad word never reaches a pre-pass walk. */
bool gfx2_valid(const uint8_t *state)
{
    return gfx2_retired_zero(state) && gfx2_words_in_range(state) && kept_values_valid(state) &&
           bindings_valid(state) && gfx2_commit_valid(state) && gfx2_frame_valid(state) &&
           gfx2_upload_valid(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
