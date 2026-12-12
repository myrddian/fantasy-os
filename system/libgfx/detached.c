/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* Sessions that are not the V1 driver's: a pane session, whose raster is RAM, or a session of
 * the V2 driver. Where a V1 entry once tested for a pane it now tests gfx_state.detached, once,
 * and calls here, so the V1 driver's own path is as short as it was before the V2 driver, and
 * the choice between the other two costs it nothing. */

/* Whether the session still has its display. Nothing takes a pane's. */
bool gfx_detached_current(void)
{
    return gfx_state.pane || gfx2_route_current();
}

/* gfx_guard: only the display can be lost, since neither kind of session waits for the Blitter.
 * To the step of a stepped upload under the V2 driver it answers GFX_GUARD_UPLOAD2, and the step
 * hands over to the driver's own (bitmap.c). */
Cons32DeviceStatus gfx_detached_guard(void)
{
    if (gfx_state.pane) {
        return CONS32_DEVICE_OK;
    }
    if (!gfx2_route_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    return gfx_state.job.kind == GFX_UPLOAD ? GFX_GUARD_UPLOAD2 : CONS32_DEVICE_OK;
}

/* gfx_fill_begin and gfx_rect_begin after their shared checks and clipping. */
Cons32DeviceStatus gfx_detached_rectangle(uint32_t kind, const GfxBox *original,
                                          const GfxBox *clipped, uint32_t color)
{
    if (!gfx_state.pane) {
        return gfx2_rectangle_begin(kind, original, clipped, color);
    }
    return kind == GFX_FILL ? gfx_pane_fill(clipped, color)
                            : gfx_pane_rect(original, clipped, color);
}

/* gfx_blit_begin after gfx_blit_clip, for a box that is not empty. */
Cons32DeviceStatus gfx_detached_blit(const GfxSurface *source, const GfxSurface *destination,
                                     const GfxBox *box, int32_t source_x, int32_t source_y,
                                     bool keyed, uint32_t key)
{
    if (gfx_state.pane) {
        return gfx_pane_blit(source, destination, box, source_x, source_y, keyed, key);
    }
    return gfx2_blit_begin(source, destination, box, source_x, source_y, keyed, key);
}

/* gfx_text_begin after its checks and clipping, for a box that is not empty: a pane session
 * draws on the CPU, and the V2 driver packs the string (v2_text.c). */
Cons32DeviceStatus gfx_detached_text_begin(const GfxBox *text, const GfxBox *clipped,
                                           uint32_t length, uint32_t color, uint32_t background)
{
    if (gfx_state.pane) {
        return gfx_pane_text_begin(text, clipped, length, color, background);
    }
    return gfx2_text_begin(text, clipped, length, color, background);
}

/* gfx_raster_copy: a pane session refuses it, and the V2 driver makes the same checks. */
Cons32DeviceStatus gfx_detached_raster_copy(int32_t x, int32_t y, const uint8_t *source,
                                            uint32_t stride, uint32_t width, uint32_t height)
{
    if (gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    if (!gfx_raster_copy_valid(x, y, source, stride, width, height)) {
        return CONS32_DEVICE_INVALID;
    }
    if (width == 0 || height == 0) {
        return CONS32_DEVICE_OK;
    }
    return gfx2_raster_copy(x, y, source, stride, width, height);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
