/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

#include "video_internal.h"

/* DRAW and DRAWD (command-list ISA v1, §Dispatch; rulings D7 and D12): the rectangle a draw
 * covers, its clip to the band target and the current band, and its cost. Every check reads
 * list words, descriptor words, CP state and machine parameters only, never device memory
 * (ruling T13), so the pre-pass and the frame clip and charge alike. */

#define DRAW_SIZE_MAX 4096
#define DRAW_BASE UINT32_C(4)
#define DRAW_ROW_EDGES UINT32_C(2)
#define PP_CYCLES_PER_EDGE UINT32_C(4)
#define GROUP_PIXELS 4
#define TILE_PIXELS 8

/* Sprite descriptor words (V1 sprite layout). */
#define SPRITE_POSITION 0
#define SPRITE_PIVOT 1
#define SPRITE_SOURCE 2
#define SPRITE_CONTROL 3
#define SPRITE_MATRIX 4
#define SPRITE_OFFSET 8
#define SPRITE_EXTENT 9
#define SPRITE_ENABLE UINT32_C(1)
#define SPRITE_AFFINE UINT32_C(2)
#define UNIFORM_MATRIX 18
#define UNIFORM_SPRITE 24
#define SPRITE_UNIFORMS 4

/* A draw needs an open band and a selected program whose references are bound now (ruling D12:
 * checked on every band's replay). */
static uint32_t draw_state(const Gfx2Cp *cp)
{
    if (!cp->band.open) {
        return GFX2_STATE;
    }
    return gfx2_program_bound(cp);
}

/* Clips a box to the band target's width and the current band's rows. An empty result is the
 * zero rectangle. */
static void draw_clip(const Gfx2Cp *cp, Video_Box box, Gfx2Rect *rect)
{
    Gfx2Surface target = {0};
    (void)gfx2_surface_read(cp->set, cp->band.target, &target);
    int32_t top = (int32_t)gfx2_band_top(cp);
    Video_Box band = {0, top, (int32_t)target.width, top + (int32_t)gfx2_band_rows(cp)};
    Video_Box clipped = video_intersect(box, band);
    *rect = (Gfx2Rect){0, 0, 0, 0};
    if (clipped.left < clipped.right && clipped.top < clipped.bottom) {
        *rect = (Gfx2Rect){clipped.left, clipped.top, clipped.right, clipped.bottom};
    }
}

/* args[0] holds signed X in 15:0 and Y in 31:16, args[1] the width and height, 1 to 4,096. The
 * box ends below 2^16, so int32_t holds it. */
uint32_t gfx2_draw_rect(Gfx2Cp *cp, const uint32_t *args, Gfx2Rect *rect)
{
    uint32_t width = args[1] & 0xffffu;
    uint32_t height = args[1] >> 16;
    if (width < 1 || width > DRAW_SIZE_MAX || height < 1 || height > DRAW_SIZE_MAX) {
        return GFX2_ENCODING;
    }
    uint32_t code = draw_state(cp);
    if (code != GFX2_VALID) {
        return code;
    }
    int32_t x = video_signed_halfword(args[0]);
    int32_t y = video_signed_halfword(args[0] >> 16);
    draw_clip(cp, (Video_Box){x, y, x + (int32_t)width, y + (int32_t)height}, rect);
    return GFX2_VALID;
}

/* The V1 destination box. Plain: [X - PX, X - PX + 8W) x [Y - PY, Y - PY + 8H), W and H from w2
 * bits 21:16 and 29:24 plus one. Affine: [X + ox, X + ox + w) x [Y + oy, Y + oy + h), ox and oy
 * the signed halves of w8, w and h from w9 bits 10:0 and 26:16 plus one. */
static Video_Box sprite_box(const uint8_t *set, uint32_t slot, uint32_t control)
{
    uint32_t position = gfx2_slot_word(set, slot, SPRITE_POSITION);
    int32_t left = video_signed_halfword(position);
    int32_t top = video_signed_halfword(position >> 16);
    int32_t width, height;
    if (control & SPRITE_AFFINE) {
        uint32_t offset = gfx2_slot_word(set, slot, SPRITE_OFFSET);
        uint32_t extent = gfx2_slot_word(set, slot, SPRITE_EXTENT);
        left += video_signed_halfword(offset);
        top += video_signed_halfword(offset >> 16);
        width = 1 + (int32_t)(extent & 0x7ffu);
        height = 1 + (int32_t)((extent >> 16) & 0x7ffu);
    } else {
        uint32_t pivot = gfx2_slot_word(set, slot, SPRITE_PIVOT);
        uint32_t source = gfx2_slot_word(set, slot, SPRITE_SOURCE);
        left -= video_signed_halfword(pivot);
        top -= video_signed_halfword(pivot >> 16);
        width = TILE_PIXELS * (1 + (int32_t)((source >> 16) & 0x3fu));
        height = TILE_PIXELS * (1 + (int32_t)((source >> 24) & 0x3fu));
    }
    return (Video_Box){left, top, left + width, top + height};
}

/* A disabled sprite still needs a band and a bound program, and covers nothing (ruling D7). */
uint32_t gfx2_draw_sprite(Gfx2Cp *cp, uint32_t slot, Gfx2Rect *rect, bool *enabled)
{
    *rect = (Gfx2Rect){0, 0, 0, 0};
    *enabled = false;
    if (slot < GFX2_FREE_SLOT) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t code = draw_state(cp);
    if (code != GFX2_VALID) {
        return code;
    }
    uint32_t control = gfx2_slot_word(cp->set, slot, SPRITE_CONTROL);
    if (control & SPRITE_ENABLE) {
        *enabled = true;
        draw_clip(cp, sprite_box(cp->set, slot, control), rect);
    }
    return GFX2_VALID;
}

/* U24-U27 take w0-w3, and U18-U21 take w4-w7 for an affine sprite or the identity otherwise.
 * They stay loaded after the draw (ruling D7). */
void gfx2_draw_sprite_load(Gfx2Cp *cp, uint32_t slot)
{
    uint32_t control = gfx2_slot_word(cp->set, slot, SPRITE_CONTROL);
    for (uint32_t i = 0; i < SPRITE_UNIFORMS; i++) {
        cp->uniform[UNIFORM_SPRITE + i] = gfx2_slot_word(cp->set, slot, SPRITE_POSITION + i);
        cp->uniform[UNIFORM_MATRIX + i] = 0;
        if (control & SPRITE_AFFINE) {
            cp->uniform[UNIFORM_MATRIX + i] = gfx2_slot_word(cp->set, slot, SPRITE_MATRIX + i);
        }
    }
    if (!(control & SPRITE_AFFINE)) {
        cp->uniform[UNIFORM_MATRIX] = GFX2_UNIFORM_ONE;
        cp->uniform[UNIFORM_MATRIX + 3] = GFX2_UNIFORM_ONE;
    }
}

/* DRAW_BASE + R x (ROW_EDGES + t) + ceil(N x r x G x R / PP_CYCLES_PER_EDGE). A clipped
 * rectangle starts at x0 >= 0, so the group floors are plain divisions. R is at most a band's
 * 1,024 rows and G at most 1,024, so the 64-bit product cannot wrap and the sum fits 32 bits. */
uint32_t gfx2_draw_cost(const Gfx2Cp *cp, const Gfx2Rect *rect)
{
    if (rect->x0 >= rect->x1 || rect->y0 >= rect->y1) {
        return DRAW_BASE;
    }
    uint64_t rows = (uint64_t)(rect->y1 - rect->y0);
    uint64_t groups = (uint64_t)((rect->x1 - 1) / GROUP_PIXELS - rect->x0 / GROUP_PIXELS + 1);
    uint64_t row_edges = DRAW_ROW_EDGES + (cp->rowtab.enabled ? 1u : 0u);
    uint64_t cycles = (uint64_t)cp->program.count * cp->program.charge * groups * rows;
    uint64_t edges = (cycles + PP_CYCLES_PER_EDGE - 1) / PP_CYCLES_PER_EDGE;
    return (uint32_t)(DRAW_BASE + rows * row_edges + edges);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
