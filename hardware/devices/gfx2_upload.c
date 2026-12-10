// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_extension_internal.h"

/* The upload registers 340-354, OPEN and ABORT (spec/devices/mmio-v14-upload.md). */
#define UPLOAD_DEST_REG UINT32_C(0x340)
#define UPLOAD_LENGTH_REG UINT32_C(0x344)
#define UPLOAD_CONTROL_REG UINT32_C(0x348)
#define UPLOAD_STATUS_REG UINT32_C(0x34c)
#define UPLOAD_REMAINING_REG UINT32_C(0x350)
#define UPLOAD_LEVEL_REG UINT32_C(0x354)

#define UPLOAD_CONTROL_OPEN UINT32_C(1)
#define UPLOAD_CONTROL_ABORT UINT32_C(2)

enum gfx2_open_result {
    OPEN_ACCEPTED,
    OPEN_BUSY,
    OPEN_VALIDATING,
    OPEN_RANGE,
    OPEN_LOCKED
};

bool gfx2_upload_unfinished(const uint8_t *state)
{
    return gfx2_word(state, GFX2_UPLOAD_STATE) != GFX2_UPLOAD_IDLE;
}

bool gfx2_upload_blocks(const uint8_t *state, const uint8_t *set)
{
    return gfx2_upload_unfinished(state) &&
           gfx2_set_touches(state, set, gfx2_word(state, GFX2_UPLOAD_RANGE_START),
                            gfx2_word(state, GFX2_UPLOAD_RANGE_LENGTH));
}

/* Word 41 is nonzero exactly when the level is, and FIFO slots at or above the level are zero.
 * Word 41 is UPLOAD_DRAIN_EDGES + 1 only between the bus transaction of a push into an empty FIFO
 * and the tick of that edge, so the level is then 1. */
static bool fifo_valid(const uint8_t *state, uint32_t level)
{
    uint32_t distance = gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN);
    if (level > GFX2_UPLOAD_FIFO_WORDS || (level != 0) != (distance != 0) ||
        (distance > GFX2_UPLOAD_DRAIN_EDGES && level != 1)) {
        return false;
    }
    for (uint32_t slot = level; slot < GFX2_UPLOAD_FIFO_WORDS; slot++) {
        if (gfx2_word(state, GFX2_UPLOAD_FIFO + slot) != 0) {
            return false;
        }
    }
    return true;
}

/* An unfinished upload: its recorded range is aligned, not empty and inside VRAM, and its level
 * is the words pushed less the words drained. */
static bool unfinished_valid(const uint8_t *state, uint32_t level)
{
    uint32_t start = gfx2_word(state, GFX2_UPLOAD_RANGE_START);
    uint32_t length = gfx2_word(state, GFX2_UPLOAD_RANGE_LENGTH);
    uint32_t remaining = gfx2_word(state, GFX2_UPLOAD_REMAINING);
    if ((start & 3u) || (length & 3u) || length == 0 ||
        (uint64_t)start + length > reg_read(state, VRAM_BYTES) || (remaining & 3u) ||
        remaining > length) {
        return false;
    }
    uint32_t pushed = (length - remaining) / 4;
    uint32_t drained = gfx2_word(state, GFX2_UPLOAD_DRAINED);
    if (drained > pushed || level != pushed - drained) {
        return false;
    }
    return gfx2_word(state, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_OPEN ? remaining != 0 : level != 0;
}

/* The word limits of gfx2_valid bound the state, the result and word 41. While a frame is RUNNING
 * or COMPLETE, an unfinished upload touches no page of the active set: it could not have been
 * opened, and step 6 would not have started the frame. */
bool gfx2_upload_valid(const uint8_t *state)
{
    uint32_t level = gfx2_word(state, GFX2_UPLOAD_LEVEL);
    if (!fifo_valid(state, level)) {
        return false;
    }
    if (!gfx2_upload_unfinished(state)) {
        return level == 0;
    }
    return unfinished_valid(state, level) &&
           (gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_IDLE ||
            !gfx2_upload_blocks(state, gfx2_set_const(state, GFX2_ACTIVE)));
}

/* A read of an upload register other than UPLOAD_CONTROL. */
uint32_t gfx2_upload_read(const uint8_t *state, uint32_t offset)
{
    switch (offset) {
    case UPLOAD_DEST_REG:
        return gfx2_word(state, GFX2_UPLOAD_DEST);
    case UPLOAD_LENGTH_REG:
        return gfx2_word(state, GFX2_UPLOAD_LENGTH);
    case UPLOAD_STATUS_REG:
        return gfx2_word(state, GFX2_UPLOAD_STATE) | gfx2_word(state, GFX2_UPLOAD_RESULT) << 4;
    case UPLOAD_REMAINING_REG:
        return gfx2_word(state, GFX2_UPLOAD_REMAINING);
    default:
        return gfx2_word(state, GFX2_UPLOAD_LEVEL);
    }
}

/* The OPEN tests in order, against the state left by the previous edge's tick. */
static uint32_t open_test(const uint8_t *state)
{
    uint32_t dest = gfx2_word(state, GFX2_UPLOAD_DEST);
    uint32_t length = gfx2_word(state, GFX2_UPLOAD_LENGTH);
    if (gfx2_upload_unfinished(state)) {
        return OPEN_BUSY;
    }
    if (gfx2_word(state, GFX2_COMMIT_STATE) == GFX2_COMMIT_VALIDATING) {
        return OPEN_VALIDATING;
    }
    if ((dest & 3u) || (length & 3u) || length == 0 ||
        (uint64_t)dest + length > reg_read(state, VRAM_BYTES)) {
        return OPEN_RANGE;
    }
    return gfx2_live_touches(state, dest, length) ? OPEN_LOCKED : OPEN_ACCEPTED;
}

static void upload_open(uint8_t *state)
{
    uint32_t result = open_test(state);
    gfx2_word_write(state, GFX2_UPLOAD_RESULT, result);
    if (result != OPEN_ACCEPTED) {
        gfx2_word_write(state, GFX2_UPLOAD_REFUSALS, gfx2_word(state, GFX2_UPLOAD_REFUSALS) + 1);
        return;
    }
    gfx2_word_write(state, GFX2_UPLOAD_STATE, GFX2_UPLOAD_OPEN);
    gfx2_word_write(state, GFX2_UPLOAD_REMAINING, gfx2_word(state, GFX2_UPLOAD_LENGTH));
    gfx2_word_write(state, GFX2_UPLOAD_LEVEL, 0);
    gfx2_word_write(state, GFX2_UPLOAD_RANGE_START, gfx2_word(state, GFX2_UPLOAD_DEST));
    gfx2_word_write(state, GFX2_UPLOAD_RANGE_LENGTH, gfx2_word(state, GFX2_UPLOAD_LENGTH));
    gfx2_word_write(state, GFX2_UPLOAD_DRAINED, 0);
    gfx2_word_write(state, GFX2_UPLOAD_NEXT_DRAIN, 0);
}

/* ABORT of an OPEN upload: pushed words still drain, so the state is DRAINING unless the FIFO is
 * empty. In any other state it has no effect. */
void gfx2_upload_abort(uint8_t *state)
{
    if (gfx2_word(state, GFX2_UPLOAD_STATE) != GFX2_UPLOAD_OPEN) {
        return;
    }
    gfx2_word_write(state, GFX2_UPLOAD_STATE,
                    gfx2_word(state, GFX2_UPLOAD_LEVEL) == 0 ? GFX2_UPLOAD_IDLE
                                                              : GFX2_UPLOAD_DRAINING);
}

static uint64_t upload_write(uint8_t *state, uint32_t offset, uint32_t data)
{
    switch (offset) {
    case UPLOAD_DEST_REG:
        gfx2_word_write(state, GFX2_UPLOAD_DEST, data);
        return CONS32_BUS_READY;
    case UPLOAD_LENGTH_REG:
        gfx2_word_write(state, GFX2_UPLOAD_LENGTH, data);
        return CONS32_BUS_READY;
    case UPLOAD_CONTROL_REG:
        break;
    default:
        return BUS_REFUSAL(DIRECTION);
    }
    if (data == UPLOAD_CONTROL_OPEN) {
        upload_open(state);
    } else if (data == UPLOAD_CONTROL_ABORT) {
        gfx2_upload_abort(state);
    } else {
        return BUS_REFUSAL(VALUE);
    }
    return CONS32_BUS_READY;
}

uint64_t gfx2_upload_register(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                              uint32_t lanes)
{
    if (lanes != 15) {
        return BUS_REFUSAL(WIDTH);
    }
    if (write) {
        return upload_write(state, offset, data);
    }
    if (offset == UPLOAD_CONTROL_REG) {
        return BUS_REFUSAL(DIRECTION);
    }
    return CONS32_BUS_READY | gfx2_upload_read(state, offset);
}
