/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

#include <string.h>

/* A draw command as the transfers it becomes (spec/abi/libg2-v1.md#the-draw-list). Clipping is
 * the frame builder's ruling F10: a FILL, COPY or KEY is clipped here and issued on the raster
 * back page, slot 1; a LINE or an EXPAND under a clip smaller than the page draws to a window
 * surface of the clip, so the device clips it with V1's pixels. A command the clip removes takes
 * no transfer. The emit trusts the command (the debug build checks it first, flavour/debug.c):
 * whatever it holds, it becomes transfers in the owner part's slots, and the device refuses a
 * field it cannot run. A source that is not a surface of the right format is slot 0, and an
 * unknown op is G2_OP_UNKNOWN, an opcode the device refuses. */

#define LOGIC_MASK 3u
#define COLOR_MAX 255u
#define G2_OP_UNKNOWN 0xFFu /* not an opcode of the command-list ISA */
#define CHARGE_AREA 0x10000000u /* three bytes a pixel at most keep gfx2_charge's product in 32 bits */
#define CHARGE_SIDES 0xC000C000u /* a side of 16,384 or more; two below keep the area in range */

/* The helpers fill the caller's storage in place: the emit runs twice for every command of every
 * submit, and the compiler copies a returned or passed structure word by word. */
void g2_box_set(GfxBox *box, int32_t x, int32_t y, int32_t w, int32_t h)
{
    box->left = x;
    box->top = y;
    box->right = x + w;
    box->bottom = y + h;
}

/* Keeps what of `box` lies inside `by`. */
void g2_box_clip(GfxBox *box, const GfxBox *by)
{
    box->left = box->left > by->left ? box->left : by->left;
    box->top = box->top > by->top ? box->top : by->top;
    box->right = box->right < by->right ? box->right : by->right;
    box->bottom = box->bottom < by->bottom ? box->bottom : by->bottom;
}

bool g2_box_empty(const GfxBox *box)
{
    return box->left >= box->right || box->top >= box->bottom;
}

void g2_emit_begin(G2Clip *clip)
{
    bool high = g2_state.mode == CONS32_G2_1024;

    g2_box_set(&clip->page, 0, 0, high ? 1024 : 640, high ? 768 : 480);
    clip->clip = clip->page;
}

void g2_operand_fixed(G2Operand *operand, uint32_t slot)
{
    operand->slot = slot;
    operand->base = 0;
    operand->width = 0;
    operand->height = 0;
    operand->stride = 0;
    operand->word3 = 0;
}

/* The destination of a LINE or an EXPAND: the whole page is slot 1, a smaller clip a window of
 * the back page, BASE its first byte in the page (libgfx-v3-frames.md#building-the-owner-part). */
void g2_operand_window(G2Operand *operand, const G2Clip *clip)
{
    const GfxBox *c = &clip->clip;
    uint32_t stride = (uint32_t)clip->page.right;

    if (memcmp(c, &clip->page, sizeof(*c)) == 0) {
        g2_operand_fixed(operand, GFX2_SLOT_RASTER);
        return;
    }
    operand->slot = 0;
    operand->base = (uint32_t)c->top * stride + (uint32_t)c->left;
    operand->width = (uint32_t)(c->right - c->left);
    operand->height = (uint32_t)(c->bottom - c->top);
    operand->stride = stride;
    operand->word3 = GFX2_SURFACE_WORD3(GFX2_FORMAT_8BPP, GFX2_ROLE_RASTER_BACK);
}

/* A source surface: the front page for CONS32_G2_FRONT, else a live asset that has a surface of
 * `format`. Its BASE is the asset's start (internal.h, the assets' note). A lost asset draws
 * whatever VRAM holds (spec/abi/libg2-v1.md#assets), so no epoch is read here. */
static bool source(G2Operand *operand, const Cons32G2Cmd *cmd, const G2Clip *clip,
                   uint32_t format)
{
    if (cmd->source == CONS32_G2_FRONT && format == CONS32_G2_8BPP) {
        g2_operand_fixed(operand, GFX2_SLOT_RASTER_FRONT);
        operand->width = (uint32_t)clip->page.right;
        operand->height = (uint32_t)clip->page.bottom;
        return true;
    }
    const G2Asset *asset = g2_asset_entry(cmd->source);
    if (asset == NULL || asset->format != format) {
        return false;
    }
    operand->slot = 0;
    operand->base = asset->vram;
    operand->width = asset->width;
    operand->height = asset->height;
    operand->stride = asset->stride;
    operand->word3 =
        GFX2_SURFACE_WORD3(format == CONS32_G2_1BPP ? GFX2_FORMAT_1BPP : GFX2_FORMAT_8BPP, 0);
    return true;
}

/* The next transfer of `out`, its operands not yet set, every word zero but the colour, the mode
 * and DST_XY, which every caller sets; g2_emit_done counts it with its charge. */
Gfx2Transfer *g2_emit_next(G2Emit *out, uint32_t op, uint32_t color, uint32_t mode)
{
    Gfx2Transfer *t = &out->transfer[out->count];

    t->op = op;
    t->source = 0;
    t->destination = 0;
    t->src_xy = 0;
    t->size = 0;
    t->color = color;
    t->mode = mode;
    t->end_xy = 0;
    return t;
}

/* gfx2_charge multiplies the height by the width in 32 bits. An unclipped EXPAND or text of
 * more than CHARGE_AREA pixels saturates its charge instead of wrapping, so it never fits a pass
 * and the pass split stays an upper bound. */
void g2_emit_done(G2Emit *out)
{
    const Gfx2Transfer *t = &out->transfer[out->count];
    uint32_t width = t->size & 0xFFFFu, height = t->size >> 16;
    bool huge = (t->size & CHARGE_SIDES) != 0 && t->op != GFX2_OP_LINE && height != 0 &&
                width > CHARGE_AREA / height; /* the division only for a side past 16,383 */

    out->charge[out->count] = huge ? 0xFFFFFFFFu : gfx2_charge(t);
    out->count++;
}

static void fill(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    GfxBox box;

    g2_box_set(&box, cmd->x, cmd->y, cmd->w, cmd->h);
    g2_box_clip(&box, &clip->clip);
    if (g2_box_empty(&box)) {
        return;
    }
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_FILL, cmd->color, cmd->mode & LOGIC_MASK);
    t->dst_xy = CONS32_PACK_XY(box.left, box.top);
    t->size = CONS32_PACK_XY(box.right - box.left, box.bottom - box.top);
    g2_operand_fixed(&out->source[out->count], 0);
    g2_operand_fixed(&out->destination[out->count], GFX2_SLOT_RASTER);
    g2_emit_done(out);
}

/* As gfx_blit_clip: the box is kept inside the clip and inside the source placed at the
 * destination, and the source point follows the box's corner. */
static void copy(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    G2Operand *from = &out->source[out->count];
    bool keyed = cmd->op == CONS32_G2_OP_KEY;
    GfxBox box, peer;

    g2_box_set(&box, cmd->x, cmd->y, cmd->w, cmd->h);
    g2_box_clip(&box, &clip->clip);
    if (source(from, cmd, clip, CONS32_G2_8BPP)) {
        g2_box_set(&peer, cmd->x - cmd->sx, cmd->y - cmd->sy, (int32_t)from->width,
                (int32_t)from->height);
        g2_box_clip(&box, &peer);
    } else {
        g2_operand_fixed(from, 0);
    }
    if (g2_box_empty(&box)) {
        return;
    }
    Gfx2Transfer *t = g2_emit_next(out, keyed ? GFX2_OP_KEY : GFX2_OP_COPY, keyed ? cmd->color : 0u,
                           cmd->mode & LOGIC_MASK);
    t->src_xy = CONS32_PACK_XY(cmd->sx + box.left - cmd->x, cmd->sy + box.top - cmd->y);
    t->dst_xy = CONS32_PACK_XY(box.left, box.top);
    t->size = CONS32_PACK_XY(box.right - box.left, box.bottom - box.top);
    g2_operand_fixed(&out->destination[out->count], GFX2_SLOT_RASTER);
    g2_emit_done(out);
}

/* The device clips an expand to the window. An origin left of or above the clip moves with its
 * source point to the clip's edge first, which draws the same pixels and keeps the window-relative
 * origin inside 16 bits. */
static void expand(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    G2Operand *from = &out->source[out->count];
    const GfxBox *c = &clip->clip;
    GfxBox box, peer;

    g2_box_set(&box, cmd->x, cmd->y, cmd->w, cmd->h);
    g2_box_clip(&box, c);
    if (source(from, cmd, clip, CONS32_G2_1BPP)) {
        g2_box_set(&peer, cmd->x - cmd->sx, cmd->y - cmd->sy, (int32_t)from->width,
                (int32_t)from->height);
        g2_box_clip(&box, &peer);
    } else {
        g2_operand_fixed(from, 0);
    }
    if (g2_box_empty(&box)) {
        return;
    }
    int32_t dx = cmd->x < c->left ? c->left - cmd->x : 0;
    int32_t dy = cmd->y < c->top ? c->top - cmd->y : 0;
    uint32_t bg = (cmd->color >> 8) & COLOR_MAX;
    uint32_t mode = (cmd->mode & LOGIC_MASK) | CONS32_BLIT_BACKGROUND(bg) |
                    ((cmd->color & CONS32_G2_OPAQUE) != 0 ? 0u : CONS32_BLIT_TRANSPARENT);
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_EXPAND, cmd->color & COLOR_MAX, mode);
    t->src_xy = CONS32_PACK_XY(cmd->sx + dx, cmd->sy + dy);
    t->dst_xy = CONS32_PACK_XY(cmd->x + dx - c->left, cmd->y + dy - c->top);
    t->size = CONS32_PACK_XY(cmd->w - dx, cmd->h - dy);
    g2_operand_window(&out->destination[out->count], clip);
    g2_emit_done(out);
}

/* A line from (x, y) to (w, h), relative to the window of the clip. One wholly outside the clip
 * takes no transfer. */
static void line(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    const GfxBox *c = &clip->clip;
    GfxBox box;

    box.left = cmd->x < cmd->w ? cmd->x : cmd->w;
    box.top = cmd->y < cmd->h ? cmd->y : cmd->h;
    box.right = (cmd->x > cmd->w ? cmd->x : cmd->w) + 1;
    box.bottom = (cmd->y > cmd->h ? cmd->y : cmd->h) + 1;
    g2_box_clip(&box, c);
    if (g2_box_empty(&box)) {
        return;
    }
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_LINE, cmd->color, cmd->mode & LOGIC_MASK);
    t->dst_xy = CONS32_PACK_XY(cmd->x - c->left, cmd->y - c->top);
    t->end_xy = CONS32_PACK_XY(cmd->w - c->left, cmd->h - c->top);
    g2_operand_fixed(&out->source[out->count], 0);
    g2_operand_window(&out->destination[out->count], clip);
    g2_emit_done(out);
}

/* An op the library does not know: one transfer the device refuses, so the release build
 * reports the command's index. */
static void unknown(G2Emit *out)
{
    g2_emit_next(out, G2_OP_UNKNOWN, 0, 0)->dst_xy = 0;
    g2_operand_fixed(&out->source[out->count], 0);
    g2_operand_fixed(&out->destination[out->count], GFX2_SLOT_RASTER);
    out->charge[out->count] = 0;
    out->count++;
}

/* A CLIP keeps what of its rectangle lies on the page; an empty one removes every command after
 * it until the next CLIP. */
static void clip_set(const Cons32G2Cmd *cmd, G2Clip *clip)
{
    g2_box_set(&clip->clip, cmd->x, cmd->y, cmd->w, cmd->h);
    g2_box_clip(&clip->clip, &clip->page);
}

/* The most common command, a FILL wholly inside the clip, as fill() would emit it but without
 * the boxes: the operands need only their slot and word 3. */
static bool fill_inside(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    const GfxBox *c = &clip->clip;
    int32_t x = cmd->x, y = cmd->y, w = cmd->w, h = cmd->h;

    if (cmd->op != CONS32_G2_OP_FILL || w <= 0 || h <= 0 || x < c->left || y < c->top ||
        x + w > c->right || y + h > c->bottom) {
        return false;
    }
    Gfx2Transfer *t = g2_emit_next(out, GFX2_OP_FILL, cmd->color, cmd->mode & LOGIC_MASK);
    t->dst_xy = CONS32_PACK_XY(x, y);
    t->size = CONS32_PACK_XY(w, h);
    out->source[0].slot = 0;
    out->source[0].word3 = 0;
    out->destination[0].slot = GFX2_SLOT_RASTER;
    out->destination[0].word3 = 0;
    g2_emit_done(out);
    return true;
}

/* OK with the command's transfers in `out`, none for a hidden command, a CLIP or one the clip
 * removes; a TEXT command's own results (list_text.c). */
Cons32DeviceStatus g2_emit(const Cons32G2Cmd *cmd, G2Clip *clip, G2Emit *out)
{
    out->count = 0;
    if ((cmd->mode & CONS32_G2_HIDE) != 0 || fill_inside(cmd, clip, out)) {
        return CONS32_DEVICE_OK;
    }
    switch (cmd->op) {
    case CONS32_G2_OP_CLIP:
        clip_set(cmd, clip);
        break;
    case CONS32_G2_OP_FILL:
        fill(cmd, clip, out);
        break;
    case CONS32_G2_OP_COPY:
    case CONS32_G2_OP_KEY:
        copy(cmd, clip, out);
        break;
    case CONS32_G2_OP_EXPAND:
        expand(cmd, clip, out);
        break;
    case CONS32_G2_OP_LINE:
        line(cmd, clip, out);
        break;
    case CONS32_G2_OP_TEXT:
        return g2_text_emit(cmd, clip, out);
    default:
        unknown(out);
        break;
    }
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
