/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define GFX_BAND_LIMIT 64u
#define GFX_EDGE_LIMIT (32768 * 256)

typedef struct {
    const volatile uint32_t *flips;
    uint32_t expected_flips;
    uint32_t status_mask;
    uint32_t expected_status;
    uint32_t mode;
    uint32_t raster;
    uint32_t route;
    uint32_t base;
} BandRoute;

static BandRoute band_route(void)
{
    uint32_t raster = gfx_state.raster;
    uint32_t route = gfx_state.route;
    uint32_t front_bit = 1u << (4u + raster);
    BandRoute target = {
        raster ? CONS32_RASTER_FLIPS_1024 : CONS32_RASTER_FLIPS_640,
        gfx_state.flips, 3u | front_bit | CONS32_BUFFER_PENDING(route),
        route | (gfx_state.front ? front_bit : 0u), gfx_state.mode, raster, route, gfx_state.raster_base,
    };
    return target;
}

static bool band_valid(const Cons32GfxBand *band)
{
    if (!gfx_signed_half(band->y) || band->height > 768u || band->color > 255u ||
        band->left < -GFX_EDGE_LIMIT || band->left > GFX_EDGE_LIMIT ||
        band->right < -GFX_EDGE_LIMIT || band->right > GFX_EDGE_LIMIT ||
        band->left_step < -GFX_EDGE_LIMIT / 4 || band->left_step > GFX_EDGE_LIMIT / 4 ||
        band->right_step < -GFX_EDGE_LIMIT / 4 || band->right_step > GFX_EDGE_LIMIT / 4) {
        return false;
    }
    int32_t end_left = band->left + (int32_t)band->height * band->left_step;
    int32_t end_right = band->right + (int32_t)band->height * band->right_step;
    return end_left >= -GFX_EDGE_LIMIT && end_left <= GFX_EDGE_LIMIT &&
           end_right >= -GFX_EDGE_LIMIT && end_right <= GFX_EDGE_LIMIT;
}

static void wait_for_band_device(uint32_t enabled)
{
    if (enabled != 0) {
        __builtin_ei();
    }
    while ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) ||
           (*CONS32_VIDEO_STATUS & 3u) == GFX_RENDER_BUSY) {
        if (enabled != 0) {
            gfx_wait(gfx_blitter_busy() ? CONS32_GFX_WAIT_BLIT : CONS32_GFX_WAIT_RENDER);
        }
    }
}

/* Each row can admit one command. Its guard and START execute with IE off. */
static Cons32DeviceStatus draw_band(const Cons32GfxBand *band, const BandRoute *target)
{
    const GfxBox *clip = &gfx_state.clip;
    int32_t y = band->y > clip->top ? band->y : clip->top;
    int32_t end = band->y + (int32_t)band->height;
    end = end > clip->bottom ? clip->bottom : end;
    if (y >= end) {
        return CONS32_DEVICE_OK;
    }

    int32_t left_step = band->left_step;
    int32_t right_step = band->right_step;
    int32_t left = band->left + (y - band->y) * left_step + 127;
    int32_t right = band->right + (y - band->y) * right_step + 127;
    uint32_t color = band->color;
    uint32_t base = target->base;
    uint32_t enabled = __builtin_rdctx(7);
    while (y < end) {
        int32_t x1 = left >> 8;
        int32_t x2 = right >> 8;
        if (x1 < clip->left) {
            x1 = clip->left;
        }
        if (x2 > clip->right) {
            x2 = clip->right;
        }
        if (x1 < x2) {
            __builtin_di();
            if (*target->flips != target->expected_flips ||
                !GFX_ROUTE_CURRENT(target->flips, target->expected_flips, target->status_mask,
                                   target->expected_status, target->raster, target->mode, target->route)) {
                if (enabled != 0) {
                    __builtin_ei();
                }
                return CONS32_DEVICE_CONFLICT;
            }
            if ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) ||
                (*CONS32_VIDEO_STATUS & 3u) == GFX_RENDER_BUSY) {
                wait_for_band_device(enabled);
                continue;
            }
            *CONS32_BLIT_DST = base;
            *CONS32_BLIT_DST_XY = CONS32_PACK_XY(x1, y);
            *CONS32_BLIT_DST_STRIDE = 0;
            *CONS32_BLIT_SIZE = 0x10000u | (uint32_t)(x2 - x1);
            *CONS32_BLIT_COLOR = color;
            /* BLIT_MODE keeps the last command's mode, a queue entry's or another owner's. */
            *CONS32_BLIT_MODE = gfx_state.logic;
            *CONS32_BLIT_START = CONS32_BLIT_FILL;
            uint32_t result = *CONS32_BLIT_STATUS;
            if (enabled != 0) {
                __builtin_ei();
            }
            if (CONS32_BLIT_RESULT(result) != 0) {
                return CONS32_DEVICE_CONFLICT;
            }
        }
        left += left_step;
        right += right_step;
        ++y;
    }
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus gfx_buffered_bands(const Cons32GfxBand *bands, uint32_t count)
{
    if (count > GFX_BAND_LIMIT || (count != 0 && !gfx_word_buffer(bands, count * sizeof(*bands)))) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_hardware_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!gfx_state.route) {
        return CONS32_DEVICE_INVALID;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!band_valid(bands + i)) {
            return CONS32_DEVICE_INVALID;
        }
    }
    if (gfx_empty(&gfx_state.clip)) {
        return CONS32_DEVICE_OK;
    }
    if (GFX_V2()) {
        return gfx2_bands(bands, count);
    }
    BandRoute target = band_route();
    for (uint32_t i = 0; i < count; i++) {
        status = draw_band(bands + i, &target);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_guard(false);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
