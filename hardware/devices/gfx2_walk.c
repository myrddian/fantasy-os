/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

#include <string.h>

/* The walker of command-list ISA v1: decode, the opcode table, the flow commands, SKIPZ, the
 * command and cost caps, group dispatch and FENCE (§Commands, §Bounds, §Frame cost). */

static Gfx2Group walk_flow;
static Gfx2Group walk_sync;

/* The opcode table: each valid opcode's group and LEN. An opcode without a group is invalid. */
static const Gfx2Command commands[256] = {
    [GFX2_OP_END] = {walk_flow, 0},  [GFX2_OP_JUMP] = {walk_flow, 0},
    [GFX2_OP_CALL] = {walk_flow, 0}, [GFX2_OP_RET] = {walk_flow, 0},
    [GFX2_OP_LOOP] = {walk_flow, 0}, [GFX2_OP_ENDL] = {walk_flow, 0},
    [GFX2_OP_SKIPZ] = {walk_flow, 0}, [GFX2_OP_FENCE] = {walk_sync, 0},
    [GFX2_OP_SURF] = {gfx2_cp_state, 0}, [GFX2_OP_PROG] = {gfx2_cp_state, 0},
    [GFX2_OP_UNI] = {gfx2_cp_state, 1},  [GFX2_OP_UNIL] = {gfx2_cp_state, 1},
    [GFX2_OP_ROWTAB] = {gfx2_cp_state, 1}, [GFX2_OP_RTAB] = {gfx2_cp_state, 0},
    [GFX2_OP_DRAW] = {gfx2_cp_dispatch, 2},  [GFX2_OP_DRAWD] = {gfx2_cp_dispatch, 0},
    [GFX2_OP_BANDS] = {gfx2_cp_dispatch, 1}, [GFX2_OP_ENDB] = {gfx2_cp_dispatch, 0},
    [GFX2_OP_LOAD] = {gfx2_cp_transfer, 0}, [GFX2_OP_STORE] = {gfx2_cp_transfer, 0},
    [GFX2_OP_MOVE] = {gfx2_cp_transfer, 0}, [GFX2_OP_COPY] = {gfx2_cp_transfer, 0},
    [GFX2_OP_KEY] = {gfx2_cp_transfer, 0}, [GFX2_OP_FILL] = {gfx2_cp_transfer, 0},
    [GFX2_OP_EXPAND] = {gfx2_cp_transfer, 0}, [GFX2_OP_LINE] = {gfx2_cp_transfer, 0},
};

const Gfx2Command *gfx2_command(uint32_t opcode)
{
    if (opcode >= 256 || commands[opcode].group == NULL) {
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

/* Clearing the state also leaves no program selected. */
void gfx2_cp_reset(Gfx2Cp *cp, const uint8_t *set)
{
    memset(cp, 0, sizeof *cp);
    cp->set = set;
    cp->uniform[GFX2_U_PA] = GFX2_UNIFORM_ONE;
    cp->uniform[GFX2_U_PD] = GFX2_UNIFORM_ONE;
}

void gfx2_cp_charge(Gfx2Cp *cp, uint32_t c, uint64_t bytes)
{
    cp->cost += c;
    cp->bytes += bytes;
}

uint64_t gfx2_cp_frame_cost(const Gfx2Cp *cp)
{
    return GFX2_FRAME_BASE + cp->cost + GFX2_L_FRAME + (cp->bytes + GFX2_R_MIN - 1) / GFX2_R_MIN;
}

/* FENCE orders work, and the model runs one command at a time, so it changes nothing. SIGNAL
 * has no row and stays invalid. */
static uint32_t walk_sync(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args)
{
    (void)state;
    (void)args;
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    gfx2_cp_charge(cp, 1, 0);
    return GFX2_VALID;
}

/* One command at cp->index, in the order a refusal is decided: cap, encoding, bank, the
 * command's own checks, cost, then where execution continues. A handler charges once, after its
 * checks, so the cost test here falls on the command whose charge first exceeds the cap (ruling
 * T8). The sums are 64-bit and cannot wrap within COMMAND_CAP commands. */
static uint32_t walk_command(Gfx2Cp *cp, const uint8_t *state)
{
    uint32_t header = gfx2_list_word(cp->set, cp->index);
    if (++cp->decoded > GFX2_COMMAND_CAP) {
        return GFX2_CAP;
    }
    const Gfx2Command *command = NULL;
    uint32_t code = gfx2_decode(header, cp->index, &command);
    if (code != GFX2_VALID) {
        return code;
    }
    uint32_t args[GFX2_LEN_MAX] = {0};
    for (uint32_t arg = 0; arg < command->length && arg < GFX2_LEN_MAX; arg++) {
        args[arg] = gfx2_list_word(cp->set, cp->index + 1 + arg);
    }
    cp->next = cp->index + 1 + command->length;
    code = command->group(cp, state, header, args);
    if (code != GFX2_VALID) {
        return code;
    }
    if (gfx2_cp_frame_cost(cp) > GFX2_FRAME_COST_MAX) {
        return GFX2_COST;
    }
    if (!cp->ended && cp->next >= GFX2_LIST_WORDS) {
        return GFX2_TARGET;
    }
    return GFX2_VALID;
}

/* Each decoded command counts toward the cap, so the walk takes at most COMMAND_CAP steps. */
uint32_t gfx2_walk(Gfx2Cp *cp, const uint8_t *state, uint32_t *index)
{
    uint32_t code = GFX2_VALID;
    while (!cp->ended && code == GFX2_VALID) {
        code = walk_command(cp, state);
        if (code == GFX2_VALID) {
            cp->index = cp->next;
        }
    }
    *index = cp->index;
    return code;
}

/* The flow commands (§Flow, §Bounds). Each has LEN 0. */

static uint32_t flow_end(Gfx2Cp *cp, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (cp->loop_depth != 0 || cp->call_depth != 0 || cp->band.open) {
        return GFX2_NESTING;
    }
    gfx2_cp_charge(cp, 1, 0);
    cp->ended = true;
    return GFX2_VALID;
}

/* JUMP and CALL targets must lie above their own command and inside the bank. */
static uint32_t forward_target(const Gfx2Cp *cp, uint32_t header)
{
    uint32_t target = GFX2_IMM(header);
    return target <= cp->index || target >= GFX2_LIST_WORDS ? GFX2_TARGET : GFX2_VALID;
}

static uint32_t flow_jump(Gfx2Cp *cp, uint32_t header)
{
    uint32_t code = forward_target(cp, header);
    if (code != GFX2_VALID) {
        return code;
    }
    gfx2_cp_charge(cp, 1, 0);
    cp->next = GFX2_IMM(header);
    return GFX2_VALID;
}

static uint32_t flow_call(Gfx2Cp *cp, uint32_t header)
{
    uint32_t code = forward_target(cp, header);
    if (code != GFX2_VALID) {
        return code;
    }
    if (cp->call_depth == GFX2_CALL_DEPTH) {
        return GFX2_NESTING;
    }
    cp->call_return[cp->call_depth] = cp->next;
    cp->call_loops[cp->call_depth] = cp->loop_depth;
    cp->call_depth++;
    gfx2_cp_charge(cp, 2, 0);
    cp->next = GFX2_IMM(header);
    return GFX2_VALID;
}

/* RET needs an open CALL and the loop depth that CALL had. */
static uint32_t flow_ret(Gfx2Cp *cp, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (cp->call_depth == 0 || cp->call_loops[cp->call_depth - 1] != cp->loop_depth) {
        return GFX2_NESTING;
    }
    cp->call_depth--;
    gfx2_cp_charge(cp, 2, 0);
    cp->next = cp->call_return[cp->call_depth];
    return GFX2_VALID;
}

static uint32_t flow_loop(Gfx2Cp *cp, uint32_t header)
{
    uint32_t count = GFX2_IMM(header);
    if (count < 1 || count > 255) {
        return GFX2_ENCODING;
    }
    if (cp->loop_depth == GFX2_LOOP_DEPTH) {
        return GFX2_NESTING;
    }
    cp->loop_start[cp->loop_depth] = cp->next;
    cp->loop_count[cp->loop_depth] = count;
    cp->loop_depth++;
    gfx2_cp_charge(cp, 1, 0);
    return GFX2_VALID;
}

/* The loops open in the current routine: those above the depth its CALL had. */
static uint32_t routine_loops(const Gfx2Cp *cp)
{
    uint32_t base = cp->call_depth == 0 ? 0 : cp->call_loops[cp->call_depth - 1];
    return cp->loop_depth - base;
}

/* ENDL closes a loop of its own routine, so a routine cannot close its caller's loop. */
static uint32_t flow_endl(Gfx2Cp *cp, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    if (routine_loops(cp) == 0) {
        return GFX2_NESTING;
    }
    uint32_t top = cp->loop_depth - 1;
    gfx2_cp_charge(cp, 1, 0);
    if (--cp->loop_count[top] != 0) {
        cp->next = cp->loop_start[top];
    } else {
        cp->loop_depth--;
    }
    return GFX2_VALID;
}

/* SKIPZ may not skip a command that opens or closes a structure. */
static bool skip_forbidden(uint32_t opcode)
{
    return opcode == GFX2_OP_LOOP || opcode == GFX2_OP_ENDL || opcode == GFX2_OP_RET ||
           opcode == GFX2_OP_BANDS || opcode == GFX2_OP_ENDB;
}

/* The skipped command is decoded and counted, and checked for its opcode and LEN only (ruling
 * T11). It costs nothing. A refusal there reports the skipped command's index. */
static uint32_t skip_next(Gfx2Cp *cp, uint32_t skipped, uint32_t header)
{
    uint32_t skipz = cp->index;
    cp->index = skipped;
    if (++cp->decoded > GFX2_COMMAND_CAP) {
        return GFX2_CAP;
    }
    const Gfx2Command *command = NULL;
    uint32_t code = gfx2_decode(header, skipped, &command);
    if (code != GFX2_VALID) {
        return code;
    }
    cp->index = skipz;
    cp->next = skipped + 1 + command->length;
    return GFX2_VALID;
}

/* The condition reads word 3 of a free slot, which is set data, so the pre-pass and the frame
 * take the same branch. */
static uint32_t flow_skipz(Gfx2Cp *cp, uint32_t header)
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
    uint32_t skipped = cp->index + 1;
    if (skipped >= GFX2_LIST_WORDS) {
        return GFX2_TARGET;
    }
    uint32_t next = gfx2_list_word(cp->set, skipped);
    if (skip_forbidden(GFX2_OPCODE(next))) {
        return GFX2_NESTING;
    }
    gfx2_cp_charge(cp, 2, 0);
    if ((gfx2_slot_word(cp->set, slot, 3) >> bit) & 1u) {
        return GFX2_VALID;
    }
    return skip_next(cp, skipped, next);
}

/* The flow group. The table routes only opcodes 00-06 here. */
static uint32_t walk_flow(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args)
{
    (void)state;
    (void)args;
    switch (GFX2_OPCODE(header)) {
    case GFX2_OP_END:
        return flow_end(cp, header);
    case GFX2_OP_JUMP:
        return flow_jump(cp, header);
    case GFX2_OP_CALL:
        return flow_call(cp, header);
    case GFX2_OP_RET:
        return flow_ret(cp, header);
    case GFX2_OP_LOOP:
        return flow_loop(cp, header);
    case GFX2_OP_ENDL:
        return flow_endl(cp, header);
    default:
        return flow_skipz(cp, header);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
