/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_CP_H
#define CONS32_GFX2_CP_H

#include "gfx2_internal.h"

/* The command processor of command-list ISA v1. One walker, gfx2_walk, executes a list's control
 * flow over a Gfx2Cp. The COMMIT pre-pass runs it with no memory attached, so each handler only
 * checks and charges. A frame start runs the same walker with the device array attached, so each
 * handler also performs its effect. The pre-pass order is thus the execution order. */

#define GFX2_SURFACE_BINDINGS 8
#define GFX2_UNIFORMS 32
#define GFX2_UNIFORM_ONE UINT32_C(0x00010000) /* U18 and U21 at reset: the identity matrix. */
#define GFX2_LEN_MAX 2                        /* The largest LEN of a v1 command. */

/* The sampling uniforms U16-U27 (pixel-processor ISA v1, §Sampling parameters). DRAWD loads the
 * matrix and the four sprite words from a sprite descriptor. */
enum gfx2_uniform {
    GFX2_U_SCROLL = 16,
    GFX2_U_LAYER,
    GFX2_U_PA,
    GFX2_U_PB,
    GFX2_U_PC,
    GFX2_U_PD,
    GFX2_U_REF_X,
    GFX2_U_REF_Y,
    GFX2_U_SPRITE_POSITION, /* Sprite word 0: X and Y. */
    GFX2_U_SPRITE_PIVOT,    /* Sprite word 1: PX and PY. */
    GFX2_U_SPRITE_SOURCE,   /* Sprite word 2: the tile base, W - 1 and H - 1. */
    GFX2_U_SPRITE_CONTROL   /* Sprite word 3: the flips and the palette bank. */
};

/* The selected program: N words from slot first, with charge r. count 0: none selected. */
typedef struct {
    uint32_t first, count, charge;
} Gfx2Program;

/* The row table binding: the surface slot ROWTAB latched (ruling D5), the first uniform U*f* and
 * the words per row k. A disabled table has every field zero. */
typedef struct {
    uint32_t slot, first, count;
    bool enabled;
} Gfx2RowTable;

/* The open band (§Band replay). It is dynamic state, not a lexical region (ruling D3): the body
 * is whatever runs between BANDS and ENDB. While open is false the other fields mean nothing. */
typedef struct {
    uint32_t target;       /* The target surface slot. */
    uint32_t height;       /* h. */
    uint32_t index, count; /* The current band b, and ceil(target height / h). */
    uint32_t body;         /* The list index of the first body command. */
    bool open;
} Gfx2Band;

/* The CP state of §Execution state, reset at the start of every frame (ruling C3). */
typedef struct {
    const uint8_t *set; /* The list bank, then the descriptor bank. */
    uint8_t *memory;    /* The device array while a frame executes. NULL in the pre-pass. */
    uint32_t front[2];  /* Raster and scene front indices at the frame's start. */
    uint32_t surface[GFX2_SURFACE_BINDINGS]; /* S0-S7: a surface slot, or 0 when unbound. */
    uint32_t uniform[GFX2_UNIFORMS];
    Gfx2Program program;
    Gfx2RowTable rowtab;
    uint32_t remap[4]; /* The first slot of remap table n, or 0 while it is unbound. */
    Gfx2Band band;
    uint64_t cost, bytes; /* The sum of the command costs, and the bytes of the memory term. */

    uint32_t index;   /* The command being executed, and the index a refusal reports. */
    uint32_t next;    /* Where execution continues. The walker sets the fall-through. */
    uint32_t decoded; /* Commands decoded so far, skipped ones and loop replays included. */
    bool ended;
    uint32_t loop_depth;
    uint32_t loop_start[GFX2_LOOP_DEPTH];
    uint32_t loop_count[GFX2_LOOP_DEPTH];
    uint32_t call_depth;
    uint32_t call_return[GFX2_CALL_DEPTH];
    uint32_t call_loops[GFX2_CALL_DEPTH]; /* The loop depth each CALL had. */
} Gfx2Cp;

/* A group handler runs the command at cp->index: it checks it, charges its cost once with
 * gfx2_cp_charge, may redirect cp->next, and performs its effect only when cp->memory is not
 * NULL. args holds the command's LEN argument words. It returns a validation code. */
typedef uint32_t Gfx2Group(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args);

/* A row of the opcode table: the group that runs the opcode and its fixed LEN. */
typedef struct {
    Gfx2Group *group;
    uint32_t length;
} Gfx2Command;

#define GFX2_OPCODE(header) ((header) >> 24)
#define GFX2_LEN(header) (((header) >> 16) & 0xffu)
#define GFX2_IMM(header) ((header) & 0xffffu)

enum gfx2_opcode {
    GFX2_OP_END = 0x00,
    GFX2_OP_JUMP,
    GFX2_OP_CALL,
    GFX2_OP_RET,
    GFX2_OP_LOOP,
    GFX2_OP_ENDL,
    GFX2_OP_SKIPZ,
    GFX2_OP_SURF = 0x10,
    GFX2_OP_PROG,
    GFX2_OP_UNI,
    GFX2_OP_UNIL,
    GFX2_OP_ROWTAB,
    GFX2_OP_RTAB,
    GFX2_OP_DRAW = 0x20,
    GFX2_OP_DRAWD,
    GFX2_OP_BANDS,
    GFX2_OP_ENDB,
    GFX2_OP_LOAD = 0x30,
    GFX2_OP_STORE,
    GFX2_OP_MOVE,
    GFX2_OP_COPY,
    GFX2_OP_KEY,
    GFX2_OP_FILL,
    GFX2_OP_EXPAND,
    GFX2_OP_LINE,
    GFX2_OP_FENCE = 0x40,
    GFX2_OP_SIGNAL
};

/* The walker (gfx2_walk.c). gfx2_cp_reset gives the reset state of a frame of the set, with no
 * memory attached. gfx2_walk executes the list from index 0 and returns the code; *index is the
 * last command it reached, the offending one on a refusal. gfx2_cp_charge adds a command's cost
 * and its bytes; gfx2_cp_frame_cost is C = FRAME_BASE + cost + L_FRAME + ceil(bytes / R_MIN). */
void gfx2_cp_reset(Gfx2Cp *cp, const uint8_t *set);
uint32_t gfx2_walk(Gfx2Cp *cp, const uint8_t *state, uint32_t *index);
void gfx2_cp_charge(Gfx2Cp *cp, uint32_t c, uint64_t bytes);
uint64_t gfx2_cp_frame_cost(const Gfx2Cp *cp);

/* One step of gfx2_walk: the command at cp->index, with its checks, its charge and, while memory
 * is attached, its effect. A SKIPZ that skips also decodes the command after it. It returns the
 * code; on GFX2_VALID the caller continues with cp->index = cp->next, as gfx2_walk does. */
uint32_t gfx2_walk_step(Gfx2Cp *cp, const uint8_t *state);

/* The command an opcode names, or NULL while the opcode is invalid. */
const Gfx2Command *gfx2_command(uint32_t opcode);

/* Decodes the header at index: ENCODING for an invalid opcode or LEN, TARGET when its arguments
 * run past the bank. On success *command is the command. */
uint32_t gfx2_decode(uint32_t header, uint32_t index, const Gfx2Command **command);

/* A surface descriptor, slots 1-31 (§Surface descriptor). Row bytes are ceil(width x bpp / 8). */
typedef struct {
    uint32_t base, width, height, stride, row_bytes;
    uint8_t format, space, role;
    bool wrap;
} Gfx2Surface;

#define GFX2_SURFACE_VALID UINT32_C(0x80000000)

enum gfx2_space {
    GFX2_SPACE_VRAM,
    GFX2_SPACE_INPUT,
    GFX2_SPACE_MAP,
    GFX2_SPACE_OUTPUT0,
    GFX2_SPACE_OUTPUT1,
    GFX2_SPACE_KEYS = 4 /* A display role's key is GFX2_SPACE_KEYS + role (ruling T13). */
};

enum gfx2_display_role {
    GFX2_ROLE_NONE,
    GFX2_ROLE_RASTER_BACK,
    GFX2_ROLE_SCENE_BACK,
    GFX2_ROLE_RASTER_FRONT,
    GFX2_ROLE_SCENE_FRONT
};

/* Surfaces (gfx2_surface.c). gfx2_surface_read decodes a slot, false outside 1-31 or with VALID
 * clear. gfx2_surfaces_check checks every valid surface in slot order (ruling T1) and returns 0,
 * DESCRIPTOR or BOUNDS. gfx2_surface_extent gives the extent of a valid roleless VRAM surface for
 * the reference mask. gfx2_surface_key is the space, or GFX2_SPACE_KEYS + role, so each display
 * role is its own space for the overlap test. gfx2_surface_memory, only while cp->memory is
 * attached, is the first byte of the surface's space, or of its resolved display page. */
bool gfx2_surface_read(const uint8_t *set, uint32_t slot, Gfx2Surface *surface);
uint32_t gfx2_surfaces_check(const uint8_t *state, const uint8_t *set);
bool gfx2_surface_extent(const uint8_t *state, const uint8_t *set, uint32_t slot,
                         Gfx2Extent *extent);
uint32_t gfx2_surface_key(const Gfx2Surface *surface);
uint8_t *gfx2_surface_memory(const Gfx2Cp *cp, const Gfx2Surface *surface);

/* The group handlers by opcode nibble: state 1x (gfx2_cp_state.c), dispatch 2x
 * (gfx2_cp_dispatch.c) and transfers 3x (gfx2_transfer.c). */
Gfx2Group gfx2_cp_state;
Gfx2Group gfx2_cp_dispatch;
Gfx2Group gfx2_cp_transfer;

/* Bands (gfx2_band.c). gfx2_band_open runs BANDS with its height argument: ruling D1's checks,
 * one edge per band, and the first band. gfx2_band_close runs ENDB: it charges and stores the
 * band, then either sets cp->next to the first body command for the next band, or closes the
 * band after the last one. Both return a validation code. The rest describe the current band of
 * an open band: its first target row, its row count, the buffer pitch Wp, and its buffer, which
 * is buffer index mod 2, or NULL while no memory is attached. */
uint32_t gfx2_band_open(Gfx2Cp *cp, const uint8_t *state, uint32_t header, uint32_t height);
uint32_t gfx2_band_close(Gfx2Cp *cp);
uint32_t gfx2_band_top(const Gfx2Cp *cp);
uint32_t gfx2_band_rows(const Gfx2Cp *cp);
uint32_t gfx2_band_pitch(const Gfx2Cp *cp);
uint8_t *gfx2_band_buffer(const Gfx2Cp *cp);

/* ROWTAB and RTAB (gfx2_cp_tables.c), called by gfx2_cp_state. Each checks, charges once and
 * latches the binding, and returns a validation code. Neither reads device memory. */
uint32_t gfx2_cp_rowtab(Gfx2Cp *cp, uint32_t header, uint32_t argument);
uint32_t gfx2_cp_rtab(Gfx2Cp *cp, uint32_t header);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
