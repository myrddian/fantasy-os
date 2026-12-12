/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer.h"

#include <stddef.h>

/* The transfer commands of command-list ISA v1 (§Commands, Transfers): the descriptor, the
 * operand rules, the joint clip, the overlap rule and the charge of every transfer. EXPAND and
 * LINE resolve their own geometry (gfx2_expand.c, gfx2_line.c). Every check reads the list and
 * descriptor words only, never device memory or a front index (ruling T13), so the pre-pass and
 * the frame decide alike. */

#define IMM_RESERVED UINT32_C(0xff00)
#define SIDE_MAX UINT32_C(4096) /* Ruling T3: the surface limit, not V1's 1,024 x 768. */
#define COLOR_MAX UINT32_C(255)
#define LOGIC_MASK UINT32_C(3)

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
    [GFX2_OP_EXPAND - GFX2_OP_LOAD] = {VIDEO_BLIT_EXPAND, SPACES_VRAM, SPACES_VRAM, true},
    [GFX2_OP_LINE - GFX2_OP_LOAD] = {VIDEO_BLIT_LINE, 0, SPACES_VRAM, true},
};

static bool reserved_words_zero(const uint32_t *words)
{
    if (words[4] != 0 || words[5] != 0) {
        return false;
    }
    for (uint32_t index = GFX2_TRANSFER_END_XY + 1; index < GFX2_SLOT_WORDS; index++) {
        if (words[index] != 0) {
            return false;
        }
    }
    return true;
}

/* The operand surfaces. A command without a source must leave its slot and SRC_XY zero, and only
 * LINE uses END_XY (ruling T6). */
static bool operands_read(const Gfx2Cp *cp, const TransferRow *row, const uint32_t *words,
                          Gfx2Transfer *transfer)
{
    uint32_t source = words[GFX2_TRANSFER_SOURCE];
    if (row->source == 0) {
        if (source != 0 || words[GFX2_TRANSFER_SRC_XY] != 0) {
            return false;
        }
    } else if (!gfx2_surface_read(cp->set, source, &transfer->source)) {
        return false;
    }
    if (row->operation != VIDEO_BLIT_LINE && words[GFX2_TRANSFER_END_XY] != 0) {
        return false;
    }
    return gfx2_surface_read(cp->set, words[GFX2_TRANSFER_DESTINATION], &transfer->destination);
}

static bool side_valid(uint32_t side)
{
    return side >= 1 && side <= SIDE_MAX;
}

/* SIZE: 1 to 4,096 each way for a rectangle, and zero for LINE, which has none (ruling T6). */
static bool size_valid(const TransferRow *row, uint32_t size)
{
    if (row->operation == VIDEO_BLIT_LINE) {
        return size == 0;
    }
    return side_valid(size & 0xffffu) && side_valid(size >> 16);
}

/* DESCRIPTOR: the reserved words, the operand slots, then COLOR, MODE and SIZE. The background
 * bits of MODE are accepted and ignored outside EXPAND (ruling T6). */
static uint32_t descriptor_code(const Gfx2Cp *cp, const TransferRow *row, const uint32_t *words,
                                Gfx2Transfer *transfer)
{
    if (!reserved_words_zero(words) || !operands_read(cp, row, words, transfer)) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t color = words[GFX2_TRANSFER_COLOR];
    uint32_t mode = words[GFX2_TRANSFER_MODE];
    if (color > COLOR_MAX || (mode & ~VIDEO_BLIT_MODE_MASK) ||
        (!row->logic && (mode & LOGIC_MASK) != VIDEO_BLIT_LOGIC_REPLACE)) {
        return GFX2_DESCRIPTOR;
    }
    if (!size_valid(row, words[GFX2_TRANSFER_SIZE])) {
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

/* [-X, row bytes - X) x [-Y, height - Y). */
Video_Box gfx2_transfer_box(const Gfx2Surface *surface, uint32_t xy)
{
    int32_t x = video_signed_halfword(xy);
    int32_t y = video_signed_halfword(xy >> 16);
    return (Video_Box){-x, -y, (int32_t)surface->row_bytes - x, (int32_t)surface->height - y};
}

/* The operand at a byte offset from the surface's BASE. The caller keeps the offset inside the
 * surface's extent, which a checked surface (ruling T1) keeps inside its space or page. */
VideoBlitOperand gfx2_transfer_operand_at(const Gfx2Surface *surface, uint64_t offset)
{
    /* WARNING: the surface field holds a Graphics V2 space key, 0-8, not a V1 surface, and the
     * keys alias real V1 surface ids. It exists only so that video_blit_overlap can compare
     * operands. Never pass this record to video_surface_region, video_blit_operand_fits or any
     * other V1 routine that resolves a surface to memory: that would apply a V1 offset to the V2
     * device array. Effects go through gfx2_surface_memory, video_blit_rows and
     * video_blit_line_walk, which take raw pointers (gfx2_transfer_run.c). */
    return (VideoBlitOperand){
        (enum video_surface)gfx2_surface_key(surface),
        (uint32_t)(surface->base + offset),
        surface->stride,
    };
}

/* The box lies inside the surface, so both sums are non-negative. */
VideoBlitOperand gfx2_transfer_operand(const Gfx2Surface *surface, uint32_t xy, Video_Box box)
{
    uint32_t x = (uint32_t)(video_signed_halfword(xy) + box.left);
    uint32_t y = (uint32_t)(video_signed_halfword(xy >> 16) + box.top);
    return gfx2_transfer_operand_at(surface, (uint64_t)y * surface->stride + x);
}

/* Clips [0, W) x [0, H) jointly to every operand and resolves what is retained. False when
 * nothing is. */
static bool clip(const TransferRow *row, const uint32_t *words, Gfx2Transfer *transfer)
{
    uint32_t size = words[GFX2_TRANSFER_SIZE];
    uint32_t src_xy = words[GFX2_TRANSFER_SRC_XY];
    uint32_t dst_xy = words[GFX2_TRANSFER_DST_XY];
    Video_Box box = {0, 0, (int32_t)(size & 0xffffu), (int32_t)(size >> 16)};
    if (row->source != 0) {
        box = video_intersect(box, gfx2_transfer_box(&transfer->source, src_xy));
    }
    box = video_intersect(box, gfx2_transfer_box(&transfer->destination, dst_xy));
    if (box.left >= box.right || box.top >= box.bottom) {
        return false;
    }
    transfer->blit.width = (uint32_t)(box.right - box.left);
    transfer->blit.height = (uint32_t)(box.bottom - box.top);
    if (row->source != 0) {
        transfer->blit.source = gfx2_transfer_operand(&transfer->source, src_xy, box);
    }
    transfer->blit.destination = gfx2_transfer_operand(&transfer->destination, dst_xy, box);
    return true;
}

/* The geometry of a checked descriptor. Only a command with a source has two intervals to
 * compare. Each display role is its own space key, so a back and a front operand never
 * intersect (ruling T13). */
static uint32_t geometry_code(const Gfx2Cp *cp, const TransferRow *row, const uint32_t *words,
                              Gfx2Transfer *transfer)
{
    switch (row->operation) {
    case VIDEO_BLIT_EXPAND:
        return gfx2_expand_resolve(cp, words, transfer);
    case VIDEO_BLIT_LINE:
        return gfx2_line_resolve(cp, words, transfer);
    default:
        if (clip(row, words, transfer) && row->source != 0 &&
            video_blit_overlap_refused(&transfer->blit)) {
            return GFX2_TRANSFER;
        }
        return GFX2_VALID;
    }
}

static const TransferRow *transfer_row(uint32_t opcode)
{
    if (opcode < GFX2_OP_LOAD || opcode > GFX2_OP_LINE) {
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
    if (slot < GFX2_FREE_SLOT) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t words[GFX2_SLOT_WORDS];
    for (uint32_t index = 0; index < GFX2_SLOT_WORDS; index++) {
        words[index] = gfx2_slot_word(cp->set, slot, index);
    }
    uint32_t code = descriptor_code(cp, row, words, transfer);
    if (code == GFX2_VALID) {
        code = space_code(row, transfer);
    }
    if (code != GFX2_VALID) {
        return code;
    }
    return geometry_code(cp, row, words, transfer);
}

/* The bytes of the memory term: the retained rectangle of each VRAM operand, EXPAND's source
 * counted in whole bytes, or the pixels a line draws (ruling T7). The destination counts twice in
 * a logic mode, which reads it before writing it. */
static uint64_t vram_bytes(const Gfx2Transfer *transfer)
{
    const VideoBlit *blit = &transfer->blit;
    uint64_t written = (uint64_t)blit->width * blit->height;
    if (blit->operation == VIDEO_BLIT_LINE) {
        written = video_blit_line_walk(blit, NULL).drawn;
    }
    uint64_t bytes = 0;
    if (blit->operation != VIDEO_BLIT_FILL && blit->operation != VIDEO_BLIT_LINE &&
        transfer->source.space == GFX2_SPACE_VRAM) {
        bytes += (uint64_t)video_blit_source_width(blit) * blit->height;
    }
    if (transfer->destination.space == GFX2_SPACE_VRAM) {
        bytes += blit->mode != VIDEO_BLIT_LOGIC_REPLACE ? 2 * written : written;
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
