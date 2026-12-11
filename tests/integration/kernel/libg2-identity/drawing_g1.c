/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_gfx.h>
#include <kernel.h>

#include "../libgfx/checkpoint.h"
#include "drawing.h"

/* identity_drawing, the LIBGFX twin (plan ruling N4): drawing.h's frames with gfx_fill,
 * gfx_blit, gfx_blit_key, gfx_expand and gfx_line in a buffered session of each raster mode,
 * presented before each checkpoint. */

#define OK(call) do { if ((call) != CONS32_DEVICE_OK) return __LINE__; } while (0)

typedef struct {
    int32_t width, height;
    uint32_t sprite, bits;
} Page;

static int32_t blit(const TwinOp *op, const Page *page)
{
    Cons32GfxBlit b = {page->sprite, CONS32_GFX_RASTER, op->sx, op->sy, op->x, op->y,
                       (uint32_t)op->w, (uint32_t)op->h, op->color};

    OK(op->op == TWIN_KEY ? gfx_blit_key(&b) : gfx_blit(&b));
    return 0;
}

static int32_t expand(const TwinOp *op, const Page *page)
{
    uint32_t bg = (op->color & TWIN_OPAQUE) != 0 ? (op->color >> 8) & 255u : CONS32_GFX_TRANSPARENT;

    OK(gfx_expand(op->x, op->y, page->bits, (uint32_t)op->w, (uint32_t)op->h, op->color & 255u,
                  bg));
    return 0;
}

static int32_t draw(const TwinOp *op, const Page *page)
{
    uint32_t w = (uint32_t)twin_size(op->w, page->width);
    uint32_t h = (uint32_t)twin_size(op->h, page->height);

    OK(gfx_blit_mode(op->mode));
    switch (op->op) {
    case TWIN_CLIP:
        OK(gfx_clip(op->x, op->y, w, h));
        return 0;
    case TWIN_FILL:
        OK(gfx_fill(op->x, op->y, w, h, op->color));
        return 0;
    case TWIN_COPY:
    case TWIN_KEY:
        return blit(op, page);
    case TWIN_EXPAND:
        return expand(op, page);
    default:
        OK(gfx_line(op->x, op->y, op->w, op->h, op->color));
        return 0;
    }
}

static int32_t frame(const TwinFrame *f, const Page *page, uint32_t checkpoint)
{
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_fill(0, 0, (uint32_t)page->width, (uint32_t)page->height, f->background));
    for (uint32_t i = 0; i < f->count; i++) {
        int32_t result = draw(&f->ops[i], page);
        if (result != 0) {
            return result;
        }
    }
    OK(gfx_present(NULL));
    (void)gfx_checkpoint(checkpoint);
    return 0;
}

static int32_t resources(Page *page)
{
    for (uint32_t i = 0; i < 256u; i++) {
        OK(gfx_palette_set(i, twin_palette[i]));
    }
    OK(gfx_bitmap_alloc(TWIN_SPRITE_W, TWIN_SPRITE_H, &page->sprite));
    OK(gfx_bitmap_upload(page->sprite, twin_sprite, sizeof(twin_sprite), TWIN_SPRITE_W));
    OK(gfx_bitmap_alloc(TWIN_BITS_W / 8u, TWIN_BITS_H, &page->bits));
    OK(gfx_bitmap_upload(page->bits, twin_bits, sizeof(twin_bits), TWIN_BITS_W / 8u));
    return 0;
}

static int32_t session(uint32_t index)
{
    Page page = {index == 0 ? 1024 : 640, index == 0 ? 768 : 480, 0, 0};
    int32_t result;

    OK(gfx_open(index == 0 ? CONS32_GFX_BUFFERED_1024 : CONS32_GFX_BUFFERED_640, 0));
    result = resources(&page);
    for (uint32_t i = 0; result == 0 && i < TWIN_CHECKPOINTS; i++) {
        result = frame(&twin_frames[i], &page, index * TWIN_CHECKPOINTS + i + 1u);
    }
    if (result == 0 && gfx_close() != CONS32_DEVICE_OK) {
        result = __LINE__;
    }
    return result;
}

int32_t main(void)
{
    twin_data();
    for (uint32_t index = 0; index < 2u; index++) {
        int32_t result = session(index);
        if (result != 0) {
            Print("GFXID drawing_g1 stopped at line %d in mode %u\n", result, index);
            return 1;
        }
    }
    gfx_checkpoints_end();
    Print("GFXID drawing_g1 done\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
