/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

uint32_t gfx_irq_save(void)
{
    uint32_t enabled = __builtin_rdctx(7);
    __builtin_di();
    return enabled;
}

void gfx_irq_restore(uint32_t enabled)
{
    if (enabled != 0) {
        __builtin_ei();
    }
}

uint32_t gfx_flip_count(void)
{
    return gfx_state.raster ? *CONS32_RASTER_FLIPS_1024 : *CONS32_RASTER_FLIPS_640;
}

uint32_t gfx_front(uint32_t status)
{
    return (status >> (4u + gfx_state.raster)) & 1u;
}

bool gfx_routing(uint32_t status)
{
    return *CONS32_VIDEO_RASTER == gfx_state.raster && *CONS32_MODE == gfx_state.mode &&
           *CONS32_RASTER_BUFFER_CONTROL == gfx_state.route && (status & 3u) == gfx_state.route;
}

/* A V2 machine has no Blitter state: its transfers run inside frames. */
bool gfx_blitter_busy(void)
{
    if (GFX_V2()) {
        return false;
    }
    return (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0;
}

/* The caller holds IE off through the batch. A latched routing change is possible only
 * if the requested and active modes differ. An outstanding flip can still retire. A pane
 * session's raster is a surface in RAM, which no routing or flip changes. */
bool gfx_epoch_current(void)
{
    /* One test keeps the V1 driver's path as short as it was: a pane session binds no driver,
     * and the V2 driver has its own check (v2_session.c). */
    if (gfx_state.driver != CONS32_GFX_DRIVER_V1) {
        return gfx_state.pane || (GFX_V2() && gfx2_route_current());
    }
    uint32_t raster = gfx_state.raster;
    uint32_t route = gfx_state.route;
    const volatile uint32_t *flips = raster ? CONS32_RASTER_FLIPS_1024 : CONS32_RASTER_FLIPS_640;
    uint32_t expected = gfx_state.flips;
    if (*flips != expected) {
        return false;
    }
    uint32_t front_bit = 1u << (4u + raster);
    uint32_t mask = 3u | front_bit | CONS32_BUFFER_PENDING(route);
    uint32_t routing = route | (gfx_state.front ? front_bit : 0u);
    return GFX_ROUTE_CURRENT(flips, expected, mask, routing, raster, gfx_state.mode, route);
}

/* A pane session draws in RAM without the Blitter, so it never waits for it, and the V2 driver's
 * transfers wait inside frames: for both, only the display can be lost. */
Cons32DeviceStatus gfx_guard(bool blit)
{
    if (gfx_state.driver != CONS32_GFX_DRIVER_V1) {
        return gfx_epoch_current() ? CONS32_DEVICE_OK : CONS32_DEVICE_CONFLICT;
    }
    if (!gfx_epoch_current()) {
        return CONS32_DEVICE_CONFLICT;
    }
    if ((*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0) {
        gfx_state.job.wait = CONS32_GFX_WAIT_BLIT;
        return CONS32_DEVICE_PENDING;
    }
    if (blit && (*CONS32_VIDEO_STATUS & 3u) == 1u) {
        gfx_state.job.wait = CONS32_GFX_WAIT_RENDER;
        return CONS32_DEVICE_PENDING;
    }
    return CONS32_DEVICE_OK;
}

GfxOperand gfx_operand(const GfxSurface *surface, int32_t x, int32_t y)
{
    GfxOperand operand = {surface->base, 0, 0};
    if (surface->raster) {
        operand.xy = CONS32_PACK_XY(x, y);
    } else {
        operand.base += (uint32_t)y * surface->stride + (uint32_t)x;
        operand.stride = surface->stride;
    }
    return operand;
}

Cons32DeviceStatus gfx_start_command(const GfxCommand *command)
{
    Cons32DeviceStatus status = gfx_guard(true);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    if (command->operation != CONS32_BLIT_FILL && command->operation != CONS32_BLIT_LINE) {
        *CONS32_BLIT_SRC = command->source.base;
        *CONS32_BLIT_SRC_XY = command->source.xy;
        *CONS32_BLIT_SRC_STRIDE = command->source.stride;
    }
    *CONS32_BLIT_DST = command->destination.base;
    *CONS32_BLIT_DST_XY = command->destination.xy;
    *CONS32_BLIT_DST_STRIDE = command->destination.stride;
    *CONS32_BLIT_SIZE = command->size;
    *CONS32_BLIT_COLOR = command->color;
    *CONS32_BLIT_MODE = command->mode;
    *CONS32_BLIT_END_XY = command->end;
    *CONS32_BLIT_START = command->operation;
    if (CONS32_BLIT_RESULT(*CONS32_BLIT_STATUS) != 0) {
        return CONS32_DEVICE_CONFLICT;
    }
    return CONS32_DEVICE_OK;
}

/* Copy, fill and key copy in the session's logic mode. */
Cons32DeviceStatus gfx_start_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color)
{
    GfxCommand command = {{0, 0, 0}, *destination, size, color, gfx_state.logic, 0, operation};
    if (source) {
        command.source = *source;
    }
    return gfx_start_command(&command);
}

Cons32DeviceStatus gfx_issue_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color)
{
    Cons32DeviceStatus status = gfx_start_blit(operation, source, destination, size, color);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    gfx_state.job.admitted = true;
    gfx_state.job.wait = CONS32_GFX_WAIT_BLIT;
    return CONS32_DEVICE_PENDING;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
