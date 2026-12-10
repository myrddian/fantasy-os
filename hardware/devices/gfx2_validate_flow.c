/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_validate.h"

#include <stddef.h>

/* The flow commands of command-list ISA v1 (§Flow, §Bounds). Each has LEN 0. */

uint32_t gfx2_flow_end(Gfx2Walk *walk, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (walk->loop_depth != 0 || walk->call_depth != 0) {
        return GFX2_NESTING;
    }
    walk->cost += 1;
    walk->ended = true;
    return GFX2_VALID;
}

/* JUMP and CALL targets must lie above their own command and inside the bank. */
static uint32_t forward_target(const Gfx2Walk *walk, uint32_t header)
{
    uint32_t target = GFX2_IMM(header);
    return target <= walk->index || target >= GFX2_LIST_WORDS ? GFX2_TARGET : GFX2_VALID;
}

uint32_t gfx2_flow_jump(Gfx2Walk *walk, uint32_t header)
{
    uint32_t code = forward_target(walk, header);
    if (code != GFX2_VALID) {
        return code;
    }
    walk->cost += 1;
    walk->next = GFX2_IMM(header);
    return GFX2_VALID;
}

uint32_t gfx2_flow_call(Gfx2Walk *walk, uint32_t header)
{
    uint32_t code = forward_target(walk, header);
    if (code != GFX2_VALID) {
        return code;
    }
    if (walk->call_depth == GFX2_CALL_DEPTH) {
        return GFX2_NESTING;
    }
    walk->call_return[walk->call_depth] = walk->next;
    walk->call_loops[walk->call_depth] = walk->loop_depth;
    walk->call_depth++;
    walk->cost += 2;
    walk->next = GFX2_IMM(header);
    return GFX2_VALID;
}

/* RET needs an open CALL and the loop depth that CALL had. */
uint32_t gfx2_flow_ret(Gfx2Walk *walk, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (walk->call_depth == 0 || walk->call_loops[walk->call_depth - 1] != walk->loop_depth) {
        return GFX2_NESTING;
    }
    walk->call_depth--;
    walk->cost += 2;
    walk->next = walk->call_return[walk->call_depth];
    return GFX2_VALID;
}

uint32_t gfx2_flow_loop(Gfx2Walk *walk, uint32_t header)
{
    uint32_t count = GFX2_IMM(header);
    if (count < 1 || count > 255) {
        return GFX2_ENCODING;
    }
    if (walk->loop_depth == GFX2_LOOP_DEPTH) {
        return GFX2_NESTING;
    }
    walk->loop_start[walk->loop_depth] = walk->next;
    walk->loop_count[walk->loop_depth] = count;
    walk->loop_depth++;
    walk->cost += 1;
    return GFX2_VALID;
}

/* The loops open in the current routine: those above the depth its CALL had. */
static uint32_t routine_loops(const Gfx2Walk *walk)
{
    uint32_t base = walk->call_depth == 0 ? 0 : walk->call_loops[walk->call_depth - 1];
    return walk->loop_depth - base;
}

/* ENDL closes a loop of its own routine, so a routine cannot close its caller's loop. */
uint32_t gfx2_flow_endl(Gfx2Walk *walk, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (routine_loops(walk) == 0) {
        return GFX2_NESTING;
    }
    uint32_t top = walk->loop_depth - 1;
    walk->cost += 1;
    if (--walk->loop_count[top] != 0) {
        walk->next = walk->loop_start[top];
    } else {
        walk->loop_depth--;
    }
    return GFX2_VALID;
}

/* SKIPZ may not skip a command that opens or closes a structure. Stage 4 adds BANDS and ENDB. */
static bool skip_forbidden(uint32_t opcode)
{
    return opcode == GFX2_OP_LOOP || opcode == GFX2_OP_ENDL || opcode == GFX2_OP_RET;
}

/* The skipped command is decoded and counted, and checked for its opcode and LEN only (stage 3
 * ruling T11). It costs nothing. A refusal there reports the skipped command's index. */
static uint32_t skip_next(Gfx2Walk *walk, uint32_t skipped, uint32_t header)
{
    uint32_t skipz = walk->index;
    walk->index = skipped;
    if (++walk->decoded > GFX2_COMMAND_CAP) {
        return GFX2_CAP;
    }
    const Gfx2Command *command = gfx2_command(GFX2_OPCODE(header));
    if (command == NULL || command->length != GFX2_LEN(header)) {
        return GFX2_ENCODING;
    }
    if (skipped + command->length >= GFX2_LIST_WORDS) {
        return GFX2_TARGET;
    }
    walk->index = skipz;
    walk->next = skipped + 1 + command->length;
    return GFX2_VALID;
}

uint32_t gfx2_flow_skipz(Gfx2Walk *walk, uint32_t header)
{
    uint32_t imm = GFX2_IMM(header);
    uint32_t slot = imm & 0xffu;
    uint32_t bit = (imm >> 8) & 0x1fu;
    if (imm & 0xe000u) {
        return GFX2_ENCODING;
    }
    if (slot < GFX2_FREE_SLOT) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t skipped = walk->index + 1;
    if (skipped >= GFX2_LIST_WORDS) {
        return GFX2_TARGET;
    }
    uint32_t next = gfx2_list_word(walk->set, skipped);
    if (skip_forbidden(GFX2_OPCODE(next))) {
        return GFX2_NESTING;
    }
    walk->cost += 2;
    if ((gfx2_slot_word(walk->set, slot, 3) >> bit) & 1u) {
        return GFX2_VALID;
    }
    return skip_next(walk, skipped, next);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
