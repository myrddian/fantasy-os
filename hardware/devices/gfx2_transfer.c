/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer.h"

#include "video_internal.h"

#include <stddef.h>

/* The transfer commands of command-list ISA v1 (§Commands, Transfers): the descriptor, the
 * operand rules, the joint clip, the overlap rule and the charge of LOAD, STORE, MOVE, COPY, KEY
 * and FILL. Every check reads the list and descriptor words only, never device memory or a front
 * index (ruling T13), so the pre-pass and the frame decide alike. */

#define IMM_RESERVED UINT32_C(0xff00)
#define SIDE_MAX UINT32_C(4096) /* Ruling T3: the surface limit, not V1's 1,024 x 768. */
#define COLOR_MAX UINT32_C(255)
#define LOGIC_MASK UINT32_C(3)

/* The descriptor keeps the word positions of the v11 queue descriptor. */
enum transfer_word {
    WORD_SOURCE,
    WORD_DESTINATION,
    WORD_SRC_XY,
    WORD_DST_XY,
    WORD_SIZE = 6,
    WORD_COLOR,
    WORD_MODE,
    WORD_END_XY,
};

#define SPACE(space) (1u << (space))
#define SPACES_VRAM SPACE(GFX2_SPACE_VRAM)
#define SPACES_LOAD (SPACE(GFX2_SPACE_INPUT) | SPACE(GFX2_SPACE_MAP))
#define SPACES_TRAM (SPACES_LOAD | SPACE(GFX2_SPACE_OUTPUT0) | SPACE(GFX2_SPACE_OUTPUT1))

/* A row of the spec's transfer table: the V1 operation, the spaces each operand may lie in, and
 * whether a logic mode is allowed. A command with no source spaces has no source operand. */
typedef struct {
    enum video_blit_operation operation;
    uint8_t source, destination;
    bool logic;
} TransferRow;

static const TransferRow rows[] = {
    [GFX2_OP_LOAD - GFX2_OP_LOAD] = {VIDEO_BLIT_COPY, SPACES_VRAM, SPACES_LOAD, false},
    [GFX2_OP_STORE - GFX2_OP_LOAD] = {VIDEO_BLIT_COPY, SPACES_TRAM, SPACES_VRAM, false},
    [GFX2_OP_MOVE - GFX2_OP_LOAD] = {VIDEO_BLIT_COPY, SPACES_TRAM, SPACES_TRAM, false},
    [GFX2_OP_COPY - GFX2_OP_LOAD] = {VIDEO_BLIT_COPY, SPACES_VRAM, SPACES_VRAM, true},
    [GFX2_OP_KEY - GFX2_OP_LOAD] = {VIDEO_BLIT_COLOR_KEY, SPACES_VRAM, SPACES_VRAM, true},
    [GFX2_OP_FILL - GFX2_OP_LOAD] = {VIDEO_BLIT_FILL, 0, SPACES_VRAM, true},
};

static uint32_t word(const Gfx2Cp *cp, uint32_t slot, uint32_t index)
{
    return gfx2_slot_word(cp->set, slot, index);
}

static bool reserved_words_zero(const Gfx2Cp *cp, uint32_t slot)
{
    if (word(cp, slot, 4) != 0 || word(cp, slot, 5) != 0) {
        return false;
    }
    for (uint32_t index = WORD_END_XY + 1; index < GFX2_SLOT_WORDS; index++) {
        if (word(cp, slot, index) != 0) {
            return false;
        }
    }
    return true;
}

/* The operand surfaces. A command without a source must leave its slot and SRC_XY zero, and no
 * rectangle command uses END_XY (ruling T6). */
static bool operands_read(const Gfx2Cp *cp, const TransferRow *row, uint32_t slot,
                          Gfx2Transfer *transfer)
{
    uint32_t source = word(cp, slot, WORD_SOURCE);
    if (row->source == 0) {
        if (source != 0 || word(cp, slot, WORD_SRC_XY) != 0) {
            return false;
        }
    } else if (!gfx2_surface_read(cp->set, source, &transfer->source)) {
        return false;
    }
    return word(cp, slot, WORD_END_XY) == 0 &&
           gfx2_surface_read(cp->set, word(cp, slot, WORD_DESTINATION), &transfer->destination);
}

static bool side_valid(uint32_t side)
{
    return side >= 1 && side <= SIDE_MAX;
}

/* DESCRIPTOR: the slot, the reserved words, the operand slots, then COLOR, MODE and SIZE. The
 * background bits of MODE are accepted and ignored outside EXPAND (ruling T6). */
static uint32_t descriptor_code(const Gfx2Cp *cp, const TransferRow *row, uint32_t slot,
                                Gfx2Transfer *transfer)
{
    if (slot < GFX2_FREE_SLOT || !reserved_words_zero(cp, slot) ||
        !operands_read(cp, row, slot, transfer)) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t color = word(cp, slot, WORD_COLOR);
    uint32_t mode = word(cp, slot, WORD_MODE);
    uint32_t size = word(cp, slot, WORD_SIZE);
    if (color > COLOR_MAX || (mode & ~VIDEO_BLIT_MODE_MASK) ||
        (!row->logic && (mode & LOGIC_MASK) != VIDEO_BLIT_LOGIC_REPLACE)) {
        return GFX2_DESCRIPTOR;
    }
    if (!side_valid(size & 0xffffu) || !side_valid(size >> 16)) {
        return GFX2_DESCRIPTOR;
    }
    transfer->blit.operation = row->operation;
    transfer->blit.color = (uint8_t)color;
    transfer->blit.mode = (uint8_t)(mode & LOGIC_MASK);
    return GFX2_VALID;
}

/* TRANSFER: an operand outside the spaces of the command's row, or a front page as the
 * destination. A display role lies in VRAM. */
static uint32_t space_code(const TransferRow *row, const Gfx2Transfer *transfer)
{
    if (row->source != 0 && !(row->source & SPACE(transfer->source.space))) {
        return GFX2_TRANSFER;
    }
    if (!(row->destination & SPACE(transfer->destination.space))) {
        return GFX2_TRANSFER;
    }
    uint32_t role = transfer->destination.role;
    return role == GFX2_ROLE_RASTER_FRONT || role == GFX2_ROLE_SCENE_FRONT ? GFX2_TRANSFER
                                                                           : GFX2_VALID;
}

/* The surface's byte rectangle, row bytes x height (ruling T4), in the transfer rectangle's
 * coordinates: [-X, row bytes - X) x [-Y, height - Y). */
static Video_Box surface_box(const Gfx2Surface *surface, uint32_t xy)
{
    int32_t x = video_signed_halfword(xy);
    int32_t y = video_signed_halfword(xy >> 16);
    return (Video_Box){-x, -y, (int32_t)surface->row_bytes - x, (int32_t)surface->height - y};
}

/* The retained rectangle's first byte: BASE + (Y + top) x STRIDE + X + left. The box lies inside
 * the surface, so both sums are non-negative, and a checked surface (ruling T1) keeps the offset
 * inside its space or page. */
static VideoBlitOperand operand(const Gfx2Surface *surface, uint32_t xy, Video_Box box)
{
    uint32_t x = (uint32_t)(video_signed_halfword(xy) + box.left);
    uint32_t y = (uint32_t)(video_signed_halfword(xy >> 16) + box.top);
    uint64_t offset = surface->base + (uint64_t)y * surface->stride + x;
    /* WARNING: the surface field holds a Graphics V2 space key, 0-8, not a V1 surface, and the
     * keys alias real V1 surface ids. It exists only so that video_blit_overlap can compare
     * operands. Never pass this record to video_surface_region, video_blit_operand_fits or any
     * other V1 routine that resolves a surface to memory: that would apply a V1 offset to the V2
     * device array. Effects go through gfx2_surface_memory and video_blit_rows, which take raw
     * pointers (gfx2_transfer_run.c). */
    return (VideoBlitOperand){
        (enum video_surface)gfx2_surface_key(surface),
        (uint32_t)offset,
        surface->stride,
    };
}

/* Clips [0, W) x [0, H) jointly to every operand and resolves what is retained. False when
 * nothing is. */
static bool clip(const Gfx2Cp *cp, const TransferRow *row, uint32_t slot, Gfx2Transfer *transfer)
{
    uint32_t size = word(cp, slot, WORD_SIZE);
    uint32_t src_xy = word(cp, slot, WORD_SRC_XY);
    uint32_t dst_xy = word(cp, slot, WORD_DST_XY);
    Video_Box box = {0, 0, (int32_t)(size & 0xffffu), (int32_t)(size >> 16)};
    if (row->source != 0) {
        box = video_intersect(box, surface_box(&transfer->source, src_xy));
    }
    box = video_intersect(box, surface_box(&transfer->destination, dst_xy));
    if (box.left >= box.right || box.top >= box.bottom) {
        return false;
    }
    transfer->blit.width = (uint32_t)(box.right - box.left);
    transfer->blit.height = (uint32_t)(box.bottom - box.top);
    if (row->source != 0) {
        transfer->blit.source = operand(&transfer->source, src_xy, box);
    }
    transfer->blit.destination = operand(&transfer->destination, dst_xy, box);
    return true;
}

/* EXPAND and LINE have no row until their effects exist, so they stay invalid. */
static const TransferRow *transfer_row(uint32_t opcode)
{
    if (opcode < GFX2_OP_LOAD || opcode > GFX2_OP_FILL) {
        return NULL;
    }
    return &rows[opcode - GFX2_OP_LOAD];
}

uint32_t gfx2_transfer_resolve(const Gfx2Cp *cp, uint32_t opcode, uint32_t slot,
                               Gfx2Transfer *transfer)
{
    const TransferRow *row = transfer_row(opcode);
    if (row == NULL) {
        return GFX2_ENCODING;
    }
    *transfer = (Gfx2Transfer){0};
    uint32_t code = descriptor_code(cp, row, slot, transfer);
    if (code == GFX2_VALID) {
        code = space_code(row, transfer);
    }
    if (code != GFX2_VALID) {
        return code;
    }
    /* Only a command with a source has two intervals to compare. Each display role is its own
     * space key, so a back and a front operand never intersect (ruling T13). */
    if (clip(cp, row, slot, transfer) && row->source != 0 &&
        video_blit_overlap_refused(&transfer->blit)) {
        return GFX2_TRANSFER;
    }
    return GFX2_VALID;
}

/* The bytes of the memory term: the retained rectangle of each VRAM operand, with the
 * destination counted twice in a logic mode, which reads it before writing it. */
static uint64_t vram_bytes(const Gfx2Transfer *transfer)
{
    const VideoBlit *blit = &transfer->blit;
    uint64_t rectangle = (uint64_t)blit->width * blit->height;
    uint64_t bytes = 0;
    if (blit->operation != VIDEO_BLIT_FILL && transfer->source.space == GFX2_SPACE_VRAM) {
        bytes += rectangle;
    }
    if (transfer->destination.space == GFX2_SPACE_VRAM) {
        bytes += blit->mode != VIDEO_BLIT_LOGIC_REPLACE ? 2 * rectangle : rectangle;
    }
    return bytes;
}

/* The transfer group: check, charge 1 + BLIT_EDGES and the bytes once, then the effect, only
 * while a frame has the device array attached. */
uint32_t gfx2_cp_transfer(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args)
{
    (void)state;
    (void)args;
    if (GFX2_IMM(header) & IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    Gfx2Transfer transfer;
    uint32_t code = gfx2_transfer_resolve(cp, GFX2_OPCODE(header), GFX2_IMM(header), &transfer);
    if (code != GFX2_VALID) {
        return code;
    }
    gfx2_cp_charge(cp, 1 + video_blit_cost(&transfer.blit), vram_bytes(&transfer));
    if (cp->memory != NULL) {
        gfx2_transfer_run(cp, &transfer);
    }
    return GFX2_VALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
