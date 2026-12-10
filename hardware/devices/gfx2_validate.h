/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_VALIDATE_H
#define CONS32_GFX2_VALIDATE_H

#include "gfx2_internal.h"

/* The pre-pass walker of command-list ISA v1. It executes the list's control flow in order,
 * counts every decoded command and sums the cost. */
typedef struct {
    const uint8_t *set;
    uint32_t index;   /* The command being checked, and the index a refusal reports. */
    uint32_t next;    /* Where execution continues. The walker sets the fall-through. */
    uint32_t decoded; /* Commands decoded so far, skipped ones and loop replays included. */
    uint64_t cost;    /* The sum of the command costs. */
    uint64_t bytes;   /* The bytes of the memory term. */
    bool ended;
    uint32_t loop_depth;
    uint32_t loop_start[GFX2_LOOP_DEPTH];
    uint32_t loop_count[GFX2_LOOP_DEPTH];
    uint32_t call_depth;
    uint32_t call_return[GFX2_CALL_DEPTH];
    uint32_t call_loops[GFX2_CALL_DEPTH]; /* The loop depth each CALL had. */
} Gfx2Walk;

/* A command handler checks the command at walk->index, charges its cost and may redirect
 * walk->next. It returns a validation code. */
typedef uint32_t Gfx2Handler(Gfx2Walk *walk, uint32_t header);

typedef struct {
    Gfx2Handler *handler;
    uint32_t length; /* LEN: the fixed number of argument words. */
} Gfx2Command;

#define GFX2_OPCODE(header) ((header) >> 24)
#define GFX2_LEN(header) (((header) >> 16) & 0xffu)
#define GFX2_IMM(header) ((header) & 0xffffu)

enum gfx2_opcode {
    GFX2_OP_END,
    GFX2_OP_JUMP,
    GFX2_OP_CALL,
    GFX2_OP_RET,
    GFX2_OP_LOOP,
    GFX2_OP_ENDL,
    GFX2_OP_SKIPZ
};

/* The command an opcode names, or NULL while the opcode is invalid (gfx2_validate.c). */
const Gfx2Command *gfx2_command(uint32_t opcode);

/* Decodes the header at index: ENCODING for an invalid opcode or LEN, TARGET when its arguments
 * run past the bank. On success *command is the command. */
uint32_t gfx2_decode(uint32_t header, uint32_t index, const Gfx2Command **command);

/* Flow commands (gfx2_validate_flow.c). */
Gfx2Handler gfx2_flow_end;
Gfx2Handler gfx2_flow_jump;
Gfx2Handler gfx2_flow_call;
Gfx2Handler gfx2_flow_ret;
Gfx2Handler gfx2_flow_loop;
Gfx2Handler gfx2_flow_endl;
Gfx2Handler gfx2_flow_skipz;

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
