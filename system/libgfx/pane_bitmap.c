#include "internal.h"

#include <cons32_block.h>
#include <stdlib.h>

/* The pane backend's bitmaps, blit and keyed blit (spec/abi/libgfx-v2.md). A pane session's
 * bitmaps are blocks of the program's C library heap, never graphics scratch, which belongs to
 * the graphics owner. A bitmap's entry keeps the block's address where a scratch bitmap keeps
 * its offset. Copies in replace are one MOVER or MOVEK through cons32_block.h. A logic mode, or a
 * copy within one surface whose boxes overlap, which MOVER refuses, goes pixel by pixel. */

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

/* box is the clipped destination and (source_x, source_y) the source of its corner. */
Cons32DeviceStatus gfx_pane_blit(const GfxSurface *source, const GfxSurface *destination,
                                 const GfxBox *box, int32_t source_x, int32_t source_y,
                                 bool keyed, uint32_t key)
{
    if (gfx_state.logic != CONS32_GFX_REPLACE ||
        overlapping(source, destination, box, source_x, source_y)) {
        copy_pixels(source, destination, box, source_x, source_y, keyed, key);
    } else {
        Cons32Rect rect;
        cons32_rect_set(&rect, (void *)address(destination, box->left, box->top),
                        (const void *)address(source, source_x, source_y), destination->stride,
                        source->stride, (uint32_t)(box->right - box->left),
                        (uint32_t)(box->bottom - box->top));
        rect.key = key;
        if (keyed) {
            cons32_copy_rect_key(&rect);
        } else {
            cons32_copy_rect(&rect);
        }
    }
    if (destination->raster) {
        gfx_pane_mark(box);
    }
    return CONS32_DEVICE_OK;
}
