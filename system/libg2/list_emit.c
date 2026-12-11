/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* A draw command as the transfers it becomes (spec/abi/libg2-v1.md#the-draw-list). Clipping is
 * the frame builder's ruling F10: a FILL, COPY or KEY is clipped here and issued on the raster
 * back page, slot 1; a LINE or an EXPAND under a clip smaller than the page draws to a window
 * surface of the clip, so the device clips it with V1's pixels. A command the clip removes takes
 * no transfer. Every check reads the command and the session's own state, never the device. */

#define LOGIC_MASK 3u
#define LINE_MIN (-16384)
#define LINE_MAX 16383
#define COLOR_MAX 255u
#define EXPAND_COLOR_BITS 0x1FFFFu

static GfxBox box_of(int32_t x, int32_t y, int32_t w, int32_t h)
{
    GfxBox box = {x, y, x + w, y + h};
    return box;
}

static GfxBox intersect(const GfxBox *a, const GfxBox *b)
{
    GfxBox box = {a->left > b->left ? a->left : b->left, a->top > b->top ? a->top : b->top,
                  a->right < b->right ? a->right : b->right,
                  a->bottom < b->bottom ? a->bottom : b->bottom};
    return box;
}

static bool empty(const GfxBox *box)
{
    return box->left >= box->right || box->top >= box->bottom;
}

void g2_emit_begin(G2Clip *clip)
{
    bool high = g2_state.mode == CONS32_G2_1024;

    clip->page = box_of(0, 0, high ? 1024 : 640, high ? 768 : 480);
    clip->clip = clip->page;
}

static G2Operand fixed(uint32_t slot)
{
    G2Operand operand = {slot, 0, 0, 0, 0, 0};
    return operand;
}

/* The destination of a LINE or an EXPAND: the whole page is slot 1, a smaller clip a window of
 * the back page, BASE its first byte in the page (libgfx-v3-frames.md#building-the-owner-part). */
static G2Operand window(const G2Clip *clip)
{
    const GfxBox *c = &clip->clip;
    uint32_t stride = (uint32_t)clip->page.right;
    G2Operand operand = {0, (uint32_t)c->top * stride + (uint32_t)c->left,
                         (uint32_t)(c->right - c->left), (uint32_t)(c->bottom - c->top), stride,
                         GFX2_SURFACE_WORD3(GFX2_FORMAT_8BPP, GFX2_ROLE_RASTER_BACK)};

    if (memcmp(c, &clip->page, sizeof(*c)) == 0) {
        return fixed(GFX2_SLOT_RASTER);
    }
    return operand;
}

/* A source surface: the front page for CONS32_G2_FRONT, else a live asset that has a surface of
 * `format`. Its BASE is the asset's start (internal.h, the assets' note). */
static bool source_of(const Cons32G2Cmd *cmd, const G2Clip *clip, uint32_t format, G2Operand *out)
{
    Cons32G2Asset asset;

    if (cmd->source == CONS32_G2_FRONT && format == CONS32_G2_8BPP) {
        *out = fixed(GFX2_SLOT_RASTER_FRONT);
        out->width = (uint32_t)clip->page.right;
        out->height = (uint32_t)clip->page.bottom;
        return true;
    }
    if (!g2_asset_resolve(cmd->source, &asset) || asset.format != format) {
        return false;
    }
    uint32_t code = format == CONS32_G2_1BPP ? GFX2_FORMAT_1BPP : GFX2_FORMAT_8BPP;
    G2Operand operand = {0, asset.vram, asset.width, asset.height, asset.stride,
                         GFX2_SURFACE_WORD3(code, 0)};
    *out = operand;
    return true;
}

static void add(G2Emit *out, const Gfx2Transfer *t, G2Operand source, G2Operand destination)
{
    out->transfer[out->count] = *t;
    out->source[out->count] = source;
    out->destination[out->count] = destination;
    out->count++;
}

static void fill(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    GfxBox area = box_of(cmd->x, cmd->y, cmd->w, cmd->h);
    GfxBox box = intersect(&area, &clip->clip);
    Gfx2Transfer t = {GFX2_OP_FILL, 0, 0, 0, CONS32_PACK_XY(box.left, box.top),
                      CONS32_PACK_XY(box.right - box.left, box.bottom - box.top), cmd->color,
                      cmd->mode & LOGIC_MASK, 0};

    if (!empty(&box)) {
        add(out, &t, fixed(0), fixed(GFX2_SLOT_RASTER));
    }
}

/* As gfx_blit_clip: the box is kept inside the clip and inside the source placed at the
 * destination, and the source point follows the box's corner. */
static bool copy(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    G2Operand source;
    uint32_t op = cmd->op == CONS32_G2_OP_KEY ? GFX2_OP_KEY : GFX2_OP_COPY;

    if (!source_of(cmd, clip, CONS32_G2_8BPP, &source) ||
        (op == GFX2_OP_KEY && cmd->color > COLOR_MAX)) {
        return false;
    }
    GfxBox area = box_of(cmd->x, cmd->y, cmd->w, cmd->h);
    GfxBox peer = box_of(cmd->x - cmd->sx, cmd->y - cmd->sy, (int32_t)source.width,
                         (int32_t)source.height);
    GfxBox kept = intersect(&area, &clip->clip);
    GfxBox box = intersect(&kept, &peer);
    Gfx2Transfer t = {op, 0, 0,
                      CONS32_PACK_XY(cmd->sx + box.left - cmd->x, cmd->sy + box.top - cmd->y),
                      CONS32_PACK_XY(box.left, box.top),
                      CONS32_PACK_XY(box.right - box.left, box.bottom - box.top),
                      op == GFX2_OP_KEY ? cmd->color : 0u, cmd->mode & LOGIC_MASK, 0};

    if (!empty(&box)) {
        add(out, &t, source, fixed(GFX2_SLOT_RASTER));
    }
    return true;
}

/* The device clips an expand to the window. An origin left of or above the clip moves with its
 * source point to the clip's edge first, which draws the same pixels and keeps the window-relative
 * origin inside 16 bits. */
static bool expand(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    G2Operand source;
    const GfxBox *c = &clip->clip;

    if (!source_of(cmd, clip, CONS32_G2_1BPP, &source) || (cmd->color & ~EXPAND_COLOR_BITS) != 0) {
        return false;
    }
    GfxBox area = box_of(cmd->x, cmd->y, cmd->w, cmd->h);
    GfxBox peer = box_of(cmd->x - cmd->sx, cmd->y - cmd->sy, (int32_t)source.width,
                         (int32_t)source.height);
    GfxBox kept = intersect(&area, c);
    GfxBox box = intersect(&kept, &peer);
    if (empty(&box)) {
        return true;
    }
    int32_t dx = area.left < c->left ? c->left - area.left : 0;
    int32_t dy = area.top < c->top ? c->top - area.top : 0;
    uint32_t bg = (cmd->color >> 8) & COLOR_MAX;
    uint32_t mode = (cmd->mode & LOGIC_MASK) | CONS32_BLIT_BACKGROUND(bg) |
                    ((cmd->color & CONS32_G2_OPAQUE) != 0 ? 0u : CONS32_BLIT_TRANSPARENT);
    Gfx2Transfer t = {GFX2_OP_EXPAND, 0, 0, CONS32_PACK_XY(cmd->sx + dx, cmd->sy + dy),
                      CONS32_PACK_XY(area.left + dx - c->left, area.top + dy - c->top),
                      CONS32_PACK_XY(cmd->w - dx, cmd->h - dy), cmd->color & COLOR_MAX, mode, 0};

    add(out, &t, source, window(clip));
    return true;
}

static bool in_line_range(int32_t value)
{
    return value >= LINE_MIN && value <= LINE_MAX;
}

/* A line from (x, y) to (w, h), relative to the window of the clip. One wholly outside the clip
 * takes no transfer. */
static bool line(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out)
{
    const GfxBox *c = &clip->clip;

    if (!in_line_range(cmd->x) || !in_line_range(cmd->y) || !in_line_range(cmd->w) ||
        !in_line_range(cmd->h) || cmd->color > COLOR_MAX) {
        return false;
    }
    GfxBox bounds = {cmd->x < cmd->w ? cmd->x : cmd->w, cmd->y < cmd->h ? cmd->y : cmd->h,
                     (cmd->x > cmd->w ? cmd->x : cmd->w) + 1,
                     (cmd->y > cmd->h ? cmd->y : cmd->h) + 1};
    GfxBox box = intersect(&bounds, c);
    Gfx2Transfer t = {GFX2_OP_LINE, 0, 0, 0, CONS32_PACK_XY(cmd->x - c->left, cmd->y - c->top), 0,
                      cmd->color, cmd->mode & LOGIC_MASK,
                      CONS32_PACK_XY(cmd->w - c->left, cmd->h - c->top)};

    if (!empty(&box)) {
        add(out, &t, fixed(0), window(clip));
    }
    return true;
}

/* A CLIP keeps what of its rectangle lies on the page; an empty one removes every command after
 * it until the next CLIP. */
static void clip_set(const Cons32G2Cmd *cmd, G2Clip *clip)
{
    GfxBox area = box_of(cmd->x, cmd->y, cmd->w, cmd->h);

    clip->clip = intersect(&area, &clip->page);
}

/* OK with the command's transfers in `out`, none for a hidden command; INVALID for a command
 * that breaks the rules of the draw list; NO_SPACE for TEXT until the atlas exists (plan
 * Task 8). */
Cons32DeviceStatus g2_emit(const Cons32G2Cmd *cmd, G2Clip *clip, G2Emit *out)
{
    bool sized = cmd->op != CONS32_G2_OP_LINE; /* a line's w and h are its end point */
    bool valid = true;

    out->count = 0;
    if ((cmd->mode & CONS32_G2_HIDE) != 0) {
        return CONS32_DEVICE_OK;
    }
    if ((cmd->mode & ~LOGIC_MASK) != 0 || cmd->reserved != 0 ||
        (sized && (cmd->w < 0 || cmd->h < 0))) {
        return CONS32_DEVICE_INVALID;
    }
    switch (cmd->op) {
    case CONS32_G2_OP_CLIP:
        clip_set(cmd, clip);
        break;
    case CONS32_G2_OP_FILL:
        valid = cmd->color <= COLOR_MAX;
        if (valid) {
            fill(cmd, clip, out);
        }
        break;
    case CONS32_G2_OP_COPY:
    case CONS32_G2_OP_KEY:
        valid = copy(cmd, clip, out);
        break;
    case CONS32_G2_OP_EXPAND:
        valid = expand(cmd, clip, out);
        break;
    case CONS32_G2_OP_LINE:
        valid = line(cmd, clip, out);
        break;
    case CONS32_G2_OP_TEXT:
        return CONS32_DEVICE_NO_SPACE;
    default:
        valid = false;
        break;
    }
    return valid ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
