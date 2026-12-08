/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_AFFINE_H
#define CONS32_AFFINE_H

#include <cons32.h>

/* Affine arithmetic stores the low word first. Products use 16-bit partials. */
static inline void cons32_affine_negate(uint32_t value[2])
{
    value[0] = 0u - value[0];
    value[1] = ~value[1] + (value[0] == 0);
}

static inline void cons32_affine_product(int32_t a, int32_t b, uint32_t value[2])
{
    uint32_t x = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t y = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t low = (x & 0xFFFFu) * (y & 0xFFFFu);
    uint32_t mid = (x >> 16) * (y & 0xFFFFu) + (low >> 16);
    uint32_t carry = (x & 0xFFFFu) * (y >> 16) + (mid & 0xFFFFu);

    value[0] = (carry << 16) | (low & 0xFFFFu);
    value[1] = (x >> 16) * (y >> 16) + (mid >> 16) + (carry >> 16);
    if ((a < 0) != (b < 0)) {
        cons32_affine_negate(value);
    }
}

static inline void cons32_affine_subtract(uint32_t value[2], const uint32_t term[2])
{
    value[1] -= term[1] + (value[0] < term[0]);
    value[0] -= term[0];
}

static inline int cons32_affine_at_least(const uint32_t a[2], const uint32_t b[2])
{
    return a[1] > b[1] || (a[1] == b[1] && a[0] >= b[0]);
}

/* Divide the unsigned magnitude scaled by 2^16. Start at the first possible
 * quotient bit and clamp beyond all packable bounds. A source offset is at
 * most 33280 in magnitude, so the scaled sum of two products fits in the
 * unsigned two-word remainder even when it exceeds the signed range. */
static inline uint32_t cons32_affine_divide(const uint32_t value[2], const uint32_t divisor[2])
{
    uint32_t remainder[2] = {value[0] << 16, (value[1] << 16) | (value[0] >> 16)};
    uint32_t trial[2] = {divisor[0], divisor[1]};
    uint32_t quotient = 0;
    uint32_t bit = 1;

    while (cons32_affine_at_least(remainder, trial)) {
        if (bit == 65536u) {
            return 65536u;
        }
        if (trial[1] >> 31) {
            break;
        }
        trial[1] = (trial[1] << 1) | (trial[0] >> 31);
        trial[0] <<= 1;
        bit <<= 1;
    }
    while (bit != 0) {
        if (cons32_affine_at_least(remainder, trial)) {
            cons32_affine_subtract(remainder, trial);
            quotient |= bit;
        }
        trial[0] = (trial[0] >> 1) | (trial[1] << 31);
        trial[1] >>= 1;
        bit >>= 1;
    }
    return quotient;
}

static inline int32_t cons32_affine_coordinate(int32_t a, int32_t x, int32_t b, int32_t y,
                                              const uint32_t divisor[2], int negative_det)
{
    uint32_t value[2];
    uint32_t term[2];

    cons32_affine_product(a, x, value);
    cons32_affine_product(b, y, term);
    cons32_affine_subtract(value, term);
    int negative = (value[1] >> 31) != 0;
    if (negative) {
        cons32_affine_negate(value);
    }
    int32_t coordinate = (int32_t)cons32_affine_divide(value, divisor);
    return negative != negative_det ? -coordinate : coordinate;
}

/* If a span exceeds the descriptor's limit, keep a window as centered on the pivot as
 * the span permits. Clip to encodable endpoints and keep a nonzero size. */
static inline int32_t cons32_affine_box_axis(int32_t low, int32_t high, uint32_t *size)
{
    int32_t origin = low;

    if (high - low > 2048) {
        origin = -1024;
        if (origin < low) {
            origin = low;
        }
        if (origin > high - 2048) {
            origin = high - 2048;
        }
        high = origin + 2048;
    }
    if (origin < -32768) {
        origin = -32768;
    }
    if (origin > 32767) {
        origin = 32767;
    }
    int32_t extent = high - origin;
    if (extent < 1) {
        extent = 1;
    }
    if (extent > 2048) {
        extent = 2048;
    }
    *size = (uint32_t)extent;
    return origin;
}

/* Map the four source corners through the inverse of a signed 16.16 matrix. Source
 * dimensions are 1–512 pixels and pivots are signed 16-bit pixels. Return words 8–9,
 * with two pixels of padding around the truncated bounds and a 1 × 1 box if singular.
 * Bounds outside the descriptor range use a clipped window centered toward the pivot. */
static inline void cons32_sprite_affine_box(const int32_t m[4], uint32_t w_px, uint32_t h_px,
                                           int32_t px, int32_t py, uint32_t words[2])
{
    uint32_t determinant[2];
    uint32_t term[2];
    int32_t left = 65536;
    int32_t top = 65536;
    int32_t right = -65536;
    int32_t bottom = -65536;
    uint32_t width;
    uint32_t height;

    cons32_affine_product(m[0], m[3], determinant);
    cons32_affine_product(m[1], m[2], term);
    cons32_affine_subtract(determinant, term);
    if ((determinant[0] | determinant[1]) == 0) {
        words[0] = 0;
        words[1] = 0;
        return;
    }
    int negative = (determinant[1] >> 31) != 0;
    if (negative) {
        cons32_affine_negate(determinant);
    }

    for (int corner = 0; corner < 4; ++corner) {
        int32_t x = ((corner & 1) != 0 ? (int32_t)w_px : 0) - px;
        int32_t y = ((corner & 2) != 0 ? (int32_t)h_px : 0) - py;
        int32_t u = cons32_affine_coordinate(m[3], x, m[1], y, determinant, negative);
        int32_t v = cons32_affine_coordinate(m[0], y, m[2], x, determinant, negative);

        left = u < left ? u : left;
        right = u > right ? u : right;
        top = v < top ? v : top;
        bottom = v > bottom ? v : bottom;
    }
    left = cons32_affine_box_axis(left - 2, right + 2, &width);
    top = cons32_affine_box_axis(top - 2, bottom + 2, &height);
    words[0] = CONS32_PACK_XY(left, top);
    words[1] = CONS32_BOX_SIZE(width, height);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
