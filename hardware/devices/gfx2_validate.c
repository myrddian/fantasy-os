/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_validate.h"

#include <string.h>

/* The commands by opcode. An opcode without a handler is invalid. Stage 1 knows the flow
 * commands; later stages add the state, transfer, sync and pixel commands here. */
static const Gfx2Command commands[256] = {
    [GFX2_OP_END] = {gfx2_flow_end, 0},   [GFX2_OP_JUMP] = {gfx2_flow_jump, 0},
    [GFX2_OP_CALL] = {gfx2_flow_call, 0}, [GFX2_OP_RET] = {gfx2_flow_ret, 0},
    [GFX2_OP_LOOP] = {gfx2_flow_loop, 0}, [GFX2_OP_ENDL] = {gfx2_flow_endl, 0},
    [GFX2_OP_SKIPZ] = {gfx2_flow_skipz, 0},
};

const Gfx2Command *gfx2_command(uint32_t opcode)
{
    if (opcode >= 256 || commands[opcode].handler == NULL) {
        return NULL;
    }
    return &commands[opcode];
}

uint32_t gfx2_decode(uint32_t header, uint32_t index, const Gfx2Command **command)
{
    *command = gfx2_command(GFX2_OPCODE(header));
    if (*command == NULL || (*command)->length != GFX2_LEN(header)) {
        return GFX2_ENCODING;
    }
    return index + (*command)->length >= GFX2_LIST_WORDS ? GFX2_TARGET : GFX2_VALID;
}

/* C = FRAME_BASE + the sum of the command costs + L_FRAME + ceil(bytes / R_MIN). */
static uint64_t walk_cost(const Gfx2Walk *walk)
{
    return GFX2_FRAME_BASE + walk->cost + GFX2_L_FRAME + (walk->bytes + GFX2_R_MIN - 1) / GFX2_R_MIN;
}

/* One command at walk->index, in the order a refusal is decided: cap, encoding, bank, the
 * command's own checks, cost, then where execution continues. */
static uint32_t walk_command(Gfx2Walk *walk)
{
    uint32_t header = gfx2_list_word(walk->set, walk->index);
    if (++walk->decoded > GFX2_COMMAND_CAP) {
        return GFX2_CAP;
    }
    const Gfx2Command *command = NULL;
    uint32_t code = gfx2_decode(header, walk->index, &command);
    if (code != GFX2_VALID) {
        return code;
    }
    walk->next = walk->index + 1 + command->length;
    code = command->handler(walk, header);
    if (code != GFX2_VALID) {
        return code;
    }
    if (walk_cost(walk) > GFX2_FRAME_COST_MAX) {
        return GFX2_COST;
    }
    if (!walk->ended && walk->next >= GFX2_LIST_WORDS) {
        return GFX2_TARGET;
    }
    return GFX2_VALID;
}

/* Each decoded command counts toward the cap, so the walk takes at most COMMAND_CAP steps. */
static uint32_t walk_list(Gfx2Walk *walk)
{
    while (!walk->ended) {
        uint32_t code = walk_command(walk);
        if (code != GFX2_VALID) {
            return code;
        }
        walk->index = walk->next;
    }
    return GFX2_VALID;
}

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
    if (code != GFX2_VALID) {
        return code;
    }
    Gfx2Walk walk;
    memset(&walk, 0, sizeof walk);
    walk.set = set;
    code = walk_list(&walk);
    if (code != GFX2_VALID) {
        *index = walk.index;
        return code;
    }
    *cost = (uint32_t)walk_cost(&walk);
    return GFX2_VALID;
}

/* A frame, executed atomically at its start. Stage 1 lists hold only flow commands, which
 * change no memory, so the frame is its walk. Later stages execute here. A set that does not
 * validate is never run, even in part: the code comes back and nothing changes. */
uint32_t gfx2_execute(uint8_t *state, const uint8_t *set, uint32_t *cost)
{
    uint32_t index = 0;
    return gfx2_validate(set, state, cost, &index);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
