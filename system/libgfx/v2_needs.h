/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_V2_NEEDS_H
#define CONS32_LIBGFX_V2_NEEDS_H

#include "internal.h"

/* For the files that compare ranges of the stores: v2_needs.c, v2_residency.c and v2_stream.c.
 * It is not in v2_scene.h, which every file of the library includes: the compiler emits an
 * inline function in each object that sees it. */

/* Whether a range of a store lies inside another, and how far in. A range of the tile store
 * that begins before the other's source lies in the part of it that wrapped past the store's
 * end. */
static inline bool gfx2_range_inside(uint32_t source, uint32_t bytes, uint32_t outer,
                                     uint32_t outer_bytes, uint32_t *delta)
{
    uint32_t store_end = GFX2_TILE_STORE + GFX2_TILE_STORE_BYTES;

    if (source < outer && outer + outer_bytes > store_end && outer < store_end) {
        source += GFX2_TILE_STORE_BYTES;
    }
    *delta = source - outer;
    return source >= outer && bytes <= outer_bytes && source - outer <= outer_bytes - bytes;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
