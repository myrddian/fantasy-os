/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

/* A TEXT command as its transfers (spec/abi/libg2-v1.md#text-commands), as LIBGFX's V2 text
 * draws a string (system/libgfx/v2_text.c): its `sx` glyphs, packed in its place of the atlas
 * copy the submit names, drawn by one EXPAND on the window surface of the clip, so the device
 * clips it as V1 clips each glyph. In a logic mode opaque text is a FILL of the clipped box and
 * then a transparent EXPAND, so a set pixel goes through the mode twice, as V1 draws it. An
 * origin left of or above the clip moves with its source point to the clip's edge, as an
 * EXPAND command's does. The release build trusts the command but keeps it inside its place:
 * the capacity is taken as 1 to 128 and the count as 0 to the capacity. */

#define LOGIC_MASK 3u
#define COLOR_MAX 255u
#define GLYPH_WIDTH 8

static uint32_t capacity_of(const Cons32G2Cmd *cmd)
{
    if (cmd->sy < 1) {
        return 1u;
    }
    return (uint32_t)cmd->sy > G2_TEXT_CAPACITY ? G2_TEXT_CAPACITY : (uint32_t)cmd->sy;
}

/* The current copy as the EXPAND's source: the asset's start, the whole atlas. */
static void atlas_source(G2Operand *operand)
{
    operand->slot = 0;
    operand->base = g2_atlas.vram[g2_atlas.current];
    operand->width = G2_LINE_BYTES * 8u;
    operand->height = g2_atlas.lines * G2_GLYPH_ROWS;
    operand->stride = G2_LINE_BYTES;
    operand->word3 = GFX2_SURFACE_WORD3(GFX2_FORMAT_1BPP, 0);
}

/* The place a measure assumes: the command's own, or one at the start of the atlas. */
static Cons32DeviceStatus place_of(const Cons32G2Cmd *cmd, uint32_t count, const G2Place **out)
{
    static G2Place assumed;
    uint32_t capacity = capacity_of(cmd);

    if (!g2_state.measuring) {
        return g2_atlas_place((Cons32G2Cmd *)cmd, capacity, count, out);
    }
    if (g2_atlas.lines == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }
    assumed.width = (uint8_t)(4u * ((capacity + 3u) / 4u));
    *out = &assumed;
    return CONS32_DEVICE_OK;
}

static void under_fill(const GfxBox *box, uint32_t background, uint32_t logic, G2Emit *out)
{
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_FILL, background, logic);

    t->dst_xy = CONS32_PACK_XY(box->left, box->top);
    t->size = CONS32_PACK_XY(box->right - box->left, box->bottom - box->top);
    g2_operand_fixed(&out->source[out->count], 0);
    g2_operand_fixed(&out->destination[out->count], GFX2_SLOT_RASTER);
    g2_emit_done(out);
}

Cons32DeviceStatus g2_text_emit(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    const GfxBox *c = &clip->clip;
    uint32_t capacity = capacity_of(cmd);
    uint32_t count = cmd->sx < 0 ? 0u : (uint32_t)cmd->sx;
    const G2Place *place;
    GfxBox box;

    count = count > capacity ? capacity : count;
    if (!g2_byte_buffer((const void *)cmd->source, count)) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = place_of(cmd, count, &place);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    count = count > place->width ? place->width : count;
    g2_box_set(&box, cmd->x, cmd->y, (int32_t)count * GLYPH_WIDTH, (int32_t)G2_GLYPH_ROWS);
    g2_box_clip(&box, c);
    if (g2_box_empty(&box)) {
        return CONS32_DEVICE_OK;
    }
    int32_t dx = cmd->x < c->left ? c->left - cmd->x : 0;
    int32_t dy = cmd->y < c->top ? c->top - cmd->y : 0;
    uint32_t logic = cmd->mode & LOGIC_MASK;
    uint32_t background = (cmd->color >> 8) & COLOR_MAX;
    bool opaque = (cmd->color & CONS32_G2_OPAQUE) != 0;
    bool under = opaque && logic != 0;
    uint32_t mode = logic | (opaque && !under ? CONS32_BLIT_BACKGROUND(background)
                                              : CONS32_BLIT_TRANSPARENT);
    if (under) {
        under_fill(&box, background, logic, out);
    }
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_EXPAND, cmd->color & COLOR_MAX, mode);
    t->src_xy = CONS32_PACK_XY((int32_t)place->offset * GLYPH_WIDTH + dx,
                               (int32_t)(place->line * G2_GLYPH_ROWS) + dy);
    t->dst_xy = CONS32_PACK_XY(cmd->x + dx - c->left, cmd->y + dy - c->top);
    t->size = CONS32_PACK_XY((int32_t)count * GLYPH_WIDTH - dx, (int32_t)G2_GLYPH_ROWS - dy);
    atlas_source(&out->source[out->count]);
    g2_operand_window(&out->destination[out->count], clip);
    g2_emit_done(out);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
