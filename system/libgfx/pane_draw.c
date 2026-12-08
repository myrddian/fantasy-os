/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_block.h>

/* The pane backend's fills, outline rectangles and lines (spec/abi/libgfx-v2.md). The callers
 * have validated the call and clipped it to the session clip. In replace a fill is one FILLR
 * through cons32_block.h; another logic mode reads and writes each byte back through the mode,
 * as every CPU path of LIBGFX does (spec/abi/libgfx-v1.md#blitter-v2). */

static void fill_box(const GfxBox *box, uint32_t color)
{
    uint32_t width = (uint32_t)(box->right - box->left);
    uint32_t rows = (uint32_t)(box->bottom - box->top);
    if (gfx_state.logic != CONS32_GFX_REPLACE) {
        for (int32_t y = box->top; y < box->bottom; ++y) {
            gfx_span_logic(gfx_pixel_address(box->left, y), width, color);
        }
        return;
    }
    Cons32Rect rect;
    cons32_rect_set(&rect, (void *)gfx_pixel_address(box->left, box->top), NULL, gfx_state.width, 0,
                    width, rows);
    rect.src = color;
    cons32_fill_rect(&rect); /* the surface is RAM, which never refuses: the result is 0 */
}

Cons32DeviceStatus gfx_pane_fill(const GfxBox *clipped, uint32_t color)
{
    fill_box(clipped, color);
    gfx_pane_mark(clipped);
    return CONS32_DEVICE_OK;
}

/* The original perimeter, each pixel once: the top and bottom rows whole, then the two sides. */
Cons32DeviceStatus gfx_pane_rect(const GfxBox *original, const GfxBox *clipped, uint32_t color)
{
    int32_t left = original->left;
    int32_t right = original->right - 1;
    for (int32_t y = clipped->top; y < clipped->bottom; ++y) {
        if (y == original->top || y == original->bottom - 1) {
            GfxBox row = {clipped->left, y, clipped->right, y + 1};
            fill_box(&row, color);
            continue;
        }
        if (left >= clipped->left && left < clipped->right) {
            gfx_plot(gfx_pixel_address(left, y), color);
        }
        if (right != left && right >= clipped->left && right < clipped->right) {
            gfx_plot(gfx_pixel_address(right, y), color);
        }
    }
    gfx_pane_mark(clipped);
    return CONS32_DEVICE_OK;
}

/* The CPU stepper that every LIBGFX path shares, so the pixels follow the v11 tie rule. */
Cons32DeviceStatus gfx_pane_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    GfxJob job;
    gfx_line_setup(&job, x0, y0, x1, y1, color);
    while (gfx_line_cpu(&job) == CONS32_DEVICE_PENDING) {
    }

    GfxBox ends = {
        x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, (x0 > x1 ? x0 : x1) + 1, (y0 > y1 ? y0 : y1) + 1
    };
    GfxBox drawn = gfx_intersect(&ends, &gfx_state.clip);
    gfx_pane_mark(&drawn);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
