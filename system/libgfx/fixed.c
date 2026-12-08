/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include "../lisp/fixed_sine.h"
#include <cons32_affine.h>

int32_t gfx_sin(int32_t turns)
{
    uint32_t phase = ((uint32_t)turns & 0xffffu) >> 6;
    uint32_t within = phase & 255u;
    uint32_t index = (phase & 256u) ? 256u - within : within;
    int32_t sample = (int32_t)sine_quarter[index];
    return (phase & 512u) ? -sample : sample;
}

int32_t gfx_cos(int32_t turns)
{
    return gfx_sin((int32_t)((uint32_t)turns + 16384u));
}

/* Shift the signed two-word product toward negative infinity. */
static bool quantize(const uint32_t words[2], int32_t *result)
{
    uint32_t upper = words[1] >> 16;
    uint32_t middle = (words[1] << 16) | (words[0] >> 16);
    if (upper != ((middle >> 31) ? 0xffffu : 0u)) {
        return false;
    }
    *result = (int32_t)middle;
    return true;
}

Cons32DeviceStatus gfx_fixed_mul(int32_t a, int32_t b, int32_t *result)
{
    if (!gfx_word_pointer(result)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t words[2];
    cons32_affine_product(a, b, words);
    return quantize(words, result) ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

static bool dot(int32_t a, int32_t b, int32_t c, int32_t d, int32_t *result)
{
    uint32_t left[2];
    uint32_t right[2];
    cons32_affine_product(a, b, left);
    cons32_affine_product(c, d, right);
    uint32_t low = left[0] + right[0];
    uint32_t high = left[1] + right[1] + (low < left[0]);
    if (((left[1] ^ right[1]) >> 31) == 0 && ((left[1] ^ high) >> 31) != 0) {
        return false;
    }
    uint32_t words[2] = {low, high};
    return quantize(words, result);
}

Cons32DeviceStatus gfx_matrix_mul(const Cons32GfxMatrix *a, const Cons32GfxMatrix *b,
                                  Cons32GfxMatrix *result)
{
    if (!gfx_word_buffer(a, sizeof(*a)) || !gfx_word_buffer(b, sizeof(*b)) ||
        !gfx_word_buffer(result, sizeof(*result))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32GfxMatrix value;
    if (!dot(a->pa, b->pa, a->pb, b->pc, &value.pa) ||
        !dot(a->pa, b->pb, a->pb, b->pd, &value.pb) ||
        !dot(a->pc, b->pa, a->pd, b->pc, &value.pc) ||
        !dot(a->pc, b->pb, a->pd, b->pd, &value.pd)) {
        return CONS32_DEVICE_INVALID;
    }
    *result = value;
    return CONS32_DEVICE_OK;
}

static int32_t signed_half(uint32_t bits)
{
    return (int32_t)((bits & 0xffffu) ^ 0x8000u) - 32768;
}

Cons32DeviceStatus gfx_sprite_box(const Cons32GfxMatrix *matrix, uint32_t width, uint32_t height,
                                  int32_t pivot_x, int32_t pivot_y, Cons32GfxRect *result)
{
    if (!gfx_word_buffer(matrix, sizeof(*matrix)) || !gfx_word_buffer(result, sizeof(*result)) ||
        width == 0 || width > 512u || height == 0 || height > 512u || !gfx_signed_half(pivot_x) ||
        !gfx_signed_half(pivot_y)) {
        return CONS32_DEVICE_INVALID;
    }
    int32_t m[4] = {matrix->pa, matrix->pb, matrix->pc, matrix->pd};
    uint32_t words[2];
    cons32_sprite_affine_box(m, width, height, pivot_x, pivot_y, words);
    Cons32GfxRect box = {
        signed_half(words[0]), signed_half(words[0] >> 16),
        (words[1] & 0x7ffu) + 1u, ((words[1] >> 16) & 0x7ffu) + 1u,
    };
    *result = box;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
