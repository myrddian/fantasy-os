// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

/* The push, the architectural FIFO in Graphics V2 words 48-63 and the drain step of the upload
 * window (spec/devices/mmio-v14-upload.md). Word 41, the distance to the next drain, is the only
 * timer: d(n) = max(p(n), d(n - 1)) + UPLOAD_DRAIN_EDGES. */

/* A window write resolved on its first presented edge with its wait edge taken, against the
 * state left by the previous edge's tick. The window has already answered an unaligned address
 * with ERROR; the remaining checks run in the order of plan ruling P5. */
uint64_t gfx2_upload_push(uint8_t *state, bool write, uint32_t data, uint32_t lanes,
                          uint32_t waited)
{
    if (waited == 0) {
        return 0;
    }
    if (!write) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (lanes != 15) {
        return BUS_REFUSAL(WIDTH);
    }
    if (gfx2_word(state, GFX2_UPLOAD_STATE) != GFX2_UPLOAD_OPEN) {
        return BUS_REFUSAL(SEALED);
    }
    uint32_t level = gfx2_word(state, GFX2_UPLOAD_LEVEL);
    if (level >= GFX2_UPLOAD_FIFO_WORDS) {
        return 0;
    }
    gfx2_word_write(state, GFX2_UPLOAD_FIFO + level, data);
    gfx2_word_write(state, GFX2_UPLOAD_LEVEL, level + 1);
    /* The tick of the push edge follows this transaction and takes one edge off. */
    if (level == 0) {
        gfx2_word_write(state, GFX2_UPLOAD_NEXT_DRAIN, GFX2_UPLOAD_DRAIN_EDGES + 1);
    }
    uint32_t remaining = gfx2_word(state, GFX2_UPLOAD_REMAINING) - 4;
    gfx2_word_write(state, GFX2_UPLOAD_REMAINING, remaining);
    if (remaining == 0) {
        gfx2_word_write(state, GFX2_UPLOAD_STATE, GFX2_UPLOAD_DRAINING);
    }
    return CONS32_BUS_READY;
}

/* Writes the oldest word to VRAM at the next address of the recorded range. Fail closed: a word
 * whose address would pass VRAM is dropped. A valid machine never holds one (OPEN checks the
 * range and word 40 stays below its length). */
static void drain_word(uint8_t *state)
{
    uint64_t address = (uint64_t)gfx2_word(state, GFX2_UPLOAD_RANGE_START) +
                       4 * (uint64_t)gfx2_word(state, GFX2_UPLOAD_DRAINED);
    if (address + 4 <= reg_read(state, VRAM_BYTES)) {
        le_write(state + gfx2_offset_vram(state) + address, gfx2_word(state, GFX2_UPLOAD_FIFO));
    }
}

/* Per-edge step 1. */
void gfx2_upload_drain(uint8_t *state)
{
    uint32_t distance = gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN);
    if (distance == 0) {
        return;
    }
    gfx2_word_write(state, GFX2_UPLOAD_NEXT_DRAIN, distance - 1);
    uint32_t level = gfx2_word(state, GFX2_UPLOAD_LEVEL);
    if (distance > 1 || level == 0 || level > GFX2_UPLOAD_FIFO_WORDS) {
        return;
    }
    drain_word(state);
    for (uint32_t slot = 1; slot < level; slot++) {
        gfx2_word_write(state, GFX2_UPLOAD_FIFO + slot - 1,
                        gfx2_word(state, GFX2_UPLOAD_FIFO + slot));
    }
    level--;
    gfx2_word_write(state, GFX2_UPLOAD_FIFO + level, 0);
    gfx2_word_write(state, GFX2_UPLOAD_LEVEL, level);
    gfx2_word_write(state, GFX2_UPLOAD_DRAINED, gfx2_word(state, GFX2_UPLOAD_DRAINED) + 1);
    gfx2_word_write(state, GFX2_UPLOAD_NEXT_DRAIN, level != 0 ? GFX2_UPLOAD_DRAIN_EDGES : 0);
    if (level == 0 && gfx2_word(state, GFX2_UPLOAD_STATE) == GFX2_UPLOAD_DRAINING) {
        gfx2_word_write(state, GFX2_UPLOAD_STATE, GFX2_UPLOAD_IDLE);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
