/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

bool gfx_coordinates(int32_t x, int32_t y)
{
    return x >= -32768 && x <= 32767 && y >= -32768 && y <= 32767;
}

bool gfx_area_valid(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    return gfx_coordinates(x, y) && width <= 1024u && height <= 768u;
}

GfxBox gfx_box(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    GfxBox box = {x, y, x + (int32_t)width, y + (int32_t)height};
    return box;
}

GfxBox gfx_intersect(const GfxBox *a, const GfxBox *b)
{
    GfxBox box = {
        a->left > b->left ? a->left : b->left,
        a->top > b->top ? a->top : b->top,
        a->right < b->right ? a->right : b->right,
        a->bottom < b->bottom ? a->bottom : b->bottom
    };
    return box;
}

bool gfx_empty(const GfxBox *box)
{
    return box->left >= box->right || box->top >= box->bottom;
}

GfxSurface gfx_raster_surface(void)
{
    GfxSurface surface = {
        gfx_state.raster_base, gfx_state.width, gfx_state.width, gfx_state.height, true
    };
    return surface;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
