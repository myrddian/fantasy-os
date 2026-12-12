/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

#include "video_internal.h"

/* Source coordinates (pixel-processor ISA v1, §Sampling parameters, §Coordinates, §Affine
 * accumulators; ruling D9). The numerators are V1's own, formed whole for the lane's pixel in
 * int64_t. The caller's contract is that the pixel is a target pixel, |x| and |y| at most
 * 4,096: the ISA then proves each numerator below 2^50 in magnitude, so nothing here wraps. The
 * rounding is V1's video_floor_div17, which stays its single definition. */

#define NUMERATOR_ONE (INT64_C(1) << 17)

/* One numerator: origin + a x cx + b x cy, with a and b signed 16.16 and cx, cy the doubled
 * pixel centres. */
static int64_t numerator(int64_t origin, uint32_t a, uint32_t b, int64_t cx, int64_t cy)
{
    return origin + video_signed_word(a) * cx + video_signed_word(b) * cy;
}

void gfx2_pp_numerators(const uint32_t *uniform, bool sprite, int32_t x, int32_t y, int64_t *ax,
                        int64_t *ay)
{
    int64_t origin_x = 2 * video_signed_word(uniform[GFX2_U_REF_X]);
    int64_t origin_y = 2 * video_signed_word(uniform[GFX2_U_REF_Y]);
    int64_t ux = x;
    int64_t uy = y;
    if (sprite) {
        uint32_t position = uniform[GFX2_U_SPRITE_POSITION];
        uint32_t pivot = uniform[GFX2_U_SPRITE_PIVOT];
        ux -= video_signed_halfword(position);
        uy -= video_signed_halfword(position >> 16);
        origin_x = video_signed_halfword(pivot) * NUMERATOR_ONE;
        origin_y = video_signed_halfword(pivot >> 16) * NUMERATOR_ONE;
    }
    int64_t cx = 2 * ux + 1;
    int64_t cy = 2 * uy + 1;
    *ax = numerator(origin_x, uniform[GFX2_U_PA], uniform[GFX2_U_PB], cx, cy);
    *ay = numerator(origin_y, uniform[GFX2_U_PC], uniform[GFX2_U_PD], cx, cy);
}

/* LIN: the pixel plus the scroll, or for SPR the pivot plus the pixel's offset from the sprite's
 * position. */
static void linear(const uint32_t *uniform, bool sprite, const Gfx2Lane *lane, int64_t *sx,
                   int64_t *sy)
{
    if (!sprite) {
        uint32_t scroll = uniform[GFX2_U_SCROLL];
        *sx = (int64_t)lane->x + (scroll & 0xffffu);
        *sy = (int64_t)lane->y + (scroll >> 16);
        return;
    }
    uint32_t position = uniform[GFX2_U_SPRITE_POSITION];
    uint32_t pivot = uniform[GFX2_U_SPRITE_PIVOT];
    *sx = (int64_t)video_signed_halfword(pivot) + lane->x - video_signed_halfword(position);
    *sy = (int64_t)video_signed_halfword(pivot >> 16) + lane->y -
          video_signed_halfword(position >> 16);
}

void gfx2_pp_source(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane, int64_t *sx,
                    int64_t *sy)
{
    bool sprite = GFX2_FETCH_FOP(fetch) == GFX2_FOP_SPR;
    switch (GFX2_FETCH_CM(fetch)) {
    case GFX2_CM_AFF: {
        int64_t ax, ay;
        gfx2_pp_numerators(row->uniform, sprite, lane->x, lane->y, &ax, &ay);
        *sx = video_floor_div17(ax);
        *sy = video_floor_div17(ay);
        break;
    }
    case GFX2_CM_REG:
        *sx = video_signed_word(lane->r[GFX2_FETCH_RU(fetch)]);
        *sy = video_signed_word(lane->r[GFX2_FETCH_RV(fetch)]);
        break;
    default:
        linear(row->uniform, sprite, lane, sx, sy);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
