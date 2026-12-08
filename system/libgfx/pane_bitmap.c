/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_block.h>
#include <stdlib.h>

/* The pane backend's bitmaps, blit and keyed blit (spec/abi/libgfx-v2.md). A pane session's
 * bitmaps are blocks of the program's C library heap, never graphics scratch, which belongs to
 * the graphics owner. A bitmap's entry keeps the block's address where a scratch bitmap keeps
 * its offset. Copies in replace are MOVER or MOVEK through cons32_block.h, split so that no
 * operation's rectangles meet when the boxes overlap. A logic mode goes pixel by pixel. */

uint32_t gfx_pane_memory(uint32_t size)
{
    return (uint32_t)malloc(size);
}

void gfx_pane_release(GfxBitmap *entry)
{
    free((void *)entry->offset);
    entry->handle = 0;
    entry->offset = 0;
}

void gfx_pane_release_all(void)
{
    for (uint32_t i = 0; i < GFX_BITMAP_LIMIT; ++i) {
        if (gfx_state.bitmaps[i].handle != 0) {
            gfx_pane_release(&gfx_state.bitmaps[i]);
        }
    }
}

static uint32_t address(const GfxSurface *surface, int32_t x, int32_t y)
{
    return surface->base + (uint32_t)y * surface->stride + (uint32_t)x;
}

/* A copy within one surface whose destination lies below or right of its source runs from the
 * end, so it reads only pre-copy values. */
static void copy_pixels(const GfxSurface *source, const GfxSurface *destination, const GfxBox *box,
                        int32_t source_x, int32_t source_y, bool keyed, uint32_t key)
{
    uint32_t width = (uint32_t)(box->right - box->left);
    uint32_t height = (uint32_t)(box->bottom - box->top);
    bool reverse = source->base == destination->base &&
                   (box->top > source_y || (box->top == source_y && box->left > source_x));
    for (uint32_t r = 0; r < height; ++r) {
        uint32_t row = reverse ? height - 1u - r : r;
        uint32_t from = address(source, source_x, source_y + (int32_t)row);
        uint32_t to = address(destination, box->left, box->top + (int32_t)row);
        for (uint32_t c = 0; c < width; ++c) {
            uint32_t column = reverse ? width - 1u - c : c;
            uint8_t value = *(const uint8_t *)(from + column);
            if (!keyed || value != key) {
                gfx_plot(to + column, value);
            }
        }
    }
}

static bool overlapping(const GfxSurface *source, const GfxSurface *destination, const GfxBox *box,
                        int32_t source_x, int32_t source_y)
{
    if (source->base != destination->base) {
        return false;
    }
    GfxBox from = {source_x, source_y, source_x + (box->right - box->left),
                   source_y + (box->bottom - box->top)};
    GfxBox both = gfx_intersect(&from, box);
    return !gfx_empty(&both);
}

/* One MOVER or MOVEK of a w × rows rectangle. Both rectangles are in RAM and the callers keep
 * them from meeting, so the operation never traps and never reports a refusal, which only a
 * device can give: its result is always 0. */
static void copy_rect(const GfxSurface *source, const GfxSurface *destination, int32_t sx,
                      int32_t sy, int32_t dx, int32_t dy, uint32_t width, uint32_t rows,
                      bool keyed, uint32_t key)
{
    Cons32Rect rect;
    cons32_rect_set(&rect, (void *)address(destination, dx, dy),
                    (const void *)address(source, sx, sy), destination->stride, source->stride,
                    width, rows);
    rect.key = key;
    if (keyed) {
        cons32_copy_rect_key(&rect);
    } else {
        cons32_copy_rect(&rect);
    }
}

static uint32_t distance(int32_t shift)
{
    return shift < 0 ? (uint32_t)-shift : (uint32_t)shift;
}

/* A copy within one surface whose boxes overlap, such as a scroll, as rectangle operations that
 * MOVER accepts: bands of |dy| rows, whose source and destination rows are apart, from the far
 * end; or, when only x moves, columns of |dx| side by side on the same rows. */
static void copy_overlapping(const GfxSurface *surface, const GfxBox *box, int32_t source_x,
                             int32_t source_y, bool keyed, uint32_t key)
{
    int32_t shift_x = box->left - source_x;
    int32_t shift_y = box->top - source_y;
    uint32_t width = (uint32_t)(box->right - box->left);
    uint32_t height = (uint32_t)(box->bottom - box->top);
    if (shift_y != 0) {
        uint32_t band = distance(shift_y);
        for (uint32_t done = 0; done < height;) {
            uint32_t rows = height - done < band ? height - done : band;
            int32_t r = (int32_t)(shift_y > 0 ? height - done - rows : done);
            copy_rect(surface, surface, source_x, source_y + r, box->left, box->top + r, width,
                      rows, keyed, key);
            done += rows;
        }
        return;
    }
    uint32_t chunk = distance(shift_x);
    for (uint32_t done = 0; chunk != 0 && done < width;) {
        uint32_t columns = width - done < chunk ? width - done : chunk;
        int32_t c = (int32_t)(shift_x > 0 ? width - done - columns : done);
        copy_rect(surface, surface, source_x + c, source_y, box->left + c, box->top, columns,
                  height, keyed, key);
        done += columns;
    }
}

/* box is the clipped destination and (source_x, source_y) the source of its corner. A logic
 * mode reads every destination byte, so it goes pixel by pixel. */
Cons32DeviceStatus gfx_pane_blit(const GfxSurface *source, const GfxSurface *destination,
                                 const GfxBox *box, int32_t source_x, int32_t source_y,
                                 bool keyed, uint32_t key)
{
    if (gfx_state.logic != CONS32_GFX_REPLACE) {
        copy_pixels(source, destination, box, source_x, source_y, keyed, key);
    } else if (overlapping(source, destination, box, source_x, source_y)) {
        copy_overlapping(destination, box, source_x, source_y, keyed, key);
    } else {
        copy_rect(source, destination, source_x, source_y, box->left, box->top,
                  (uint32_t)(box->right - box->left), (uint32_t)(box->bottom - box->top), keyed,
                  key);
    }
    if (destination->raster) {
        gfx_pane_mark(box);
    }
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
