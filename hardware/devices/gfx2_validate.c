/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

#include <stdlib.h>

/* The pre-pass of command-list ISA v1 (§Validation) and the frame run (§Sequential
 * equivalence). Both run gfx2_walk; only the pre-pass checks the frame descriptor and then the
 * surface descriptors (ruling T1), each reporting index 0. */

/* A page word: a multiple of 4, and the page inside VRAM. */
static uint32_t page_code(uint32_t address, uint32_t bytes, uint32_t vram, bool bounds)
{
    if (!bounds) {
        return (address & 3u) ? GFX2_DESCRIPTOR : GFX2_VALID;
    }
    return (uint64_t)address + bytes > vram ? GFX2_BOUNDS : GFX2_VALID;
}

static const uint32_t page_bytes[4] = {GFX2_RASTER_PAGE_BYTES, GFX2_RASTER_PAGE_BYTES,
                                       GFX2_SCENE_PAGE_BYTES, GFX2_SCENE_PAGE_BYTES};

/* The words of slot 0 other than the pages: reserved words, flags and the scene size. */
static uint32_t frame_words_code(const uint8_t *set)
{
    for (uint32_t word = 6; word < GFX2_SLOT_WORDS; word++) {
        if (gfx2_slot_word(set, 0, word) != 0) {
            return GFX2_DESCRIPTOR;
        }
    }
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    uint32_t valid = flags & (GFX2_RASTER_VALID | GFX2_SCENE_VALID);
    if ((flags & ~UINT32_C(0x33)) || ((flags >> 4) & ~valid)) {
        return GFX2_DESCRIPTOR;
    }
    bool size_valid = gfx2_scene_size_valid(gfx2_slot_word(set, 0, 4));
    return (flags & GFX2_SCENE_VALID) && !size_valid ? GFX2_DESCRIPTOR : GFX2_VALID;
}

/* The pages of valid pairs are mutually disjoint. */
static uint32_t pages_disjoint_code(const uint8_t *set)
{
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    for (uint32_t a = 0; a < 4; a++) {
        for (uint32_t b = a + 1; b < 4; b++) {
            if (!(flags & (UINT32_C(1) << a / 2)) || !(flags & (UINT32_C(1) << b / 2))) {
                continue;
            }
            uint64_t start_a = gfx2_slot_word(set, 0, a);
            uint64_t start_b = gfx2_slot_word(set, 0, b);
            if (start_a < start_b + page_bytes[b] && start_b < start_a + page_bytes[a]) {
                return GFX2_BOUNDS;
            }
        }
    }
    return GFX2_VALID;
}

/* The frame descriptor is checked first and reports index 0. The scene size is checked only
 * for a valid scene pair, since publication latches it only then. Page words are always
 * addresses inside VRAM; only the pages of valid pairs must be disjoint. */
static uint32_t frame_descriptor_code(const uint8_t *set, uint32_t vram)
{
    uint32_t code = frame_words_code(set);
    for (uint32_t pass = 0; pass < 2 && code == GFX2_VALID; pass++) {
        for (uint32_t page = 0; page < 4 && code == GFX2_VALID; page++) {
            code = page_code(gfx2_slot_word(set, 0, page), page_bytes[page], vram, pass == 1);
        }
    }
    return code == GFX2_VALID ? pages_disjoint_code(set) : code;
}

uint32_t gfx2_validate(const uint8_t *set, const uint8_t *state, uint32_t *cost, uint32_t *index)
{
    *index = 0;
    uint32_t code = frame_descriptor_code(set, reg_read(state, VRAM_BYTES));
    if (code == GFX2_VALID) {
        code = gfx2_surfaces_check(state, set);
    }
    if (code != GFX2_VALID) {
        return code;
    }
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    code = gfx2_walk(&cp, state, index);
    if (code != GFX2_VALID) {
        return code;
    }
    *cost = (uint32_t)gfx2_cp_frame_cost(&cp);
    return GFX2_VALID;
}

/* A frame, executed atomically at its start. The set is validated first, so a set that does not
 * validate is never run, even in part: 0 comes back and nothing changes. Then the same walker
 * runs with the device array attached, and C is the cost that walk charged. It equals the
 * pre-pass cost, since both walks visit the same commands. */
uint32_t gfx2_execute(uint8_t *state, const uint8_t *set)
{
    uint32_t cost = 0;
    uint32_t index = 0;
    if (gfx2_validate(set, state, &cost, &index) != GFX2_VALID) {
        return 0;
    }
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    cp.memory = state;
    cp.front[0] = gfx2_word(state, GFX2_RASTER_FRONT) & 1u;
    cp.front[1] = gfx2_word(state, GFX2_SCENE_FRONT) & 1u;
    if (gfx2_walk(&cp, state, &index) != GFX2_VALID) {
        abort(); /* The effect walk disagrees with the check walk: a model fault (ruling T13). */
    }
    return (uint32_t)gfx2_cp_frame_cost(&cp);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
