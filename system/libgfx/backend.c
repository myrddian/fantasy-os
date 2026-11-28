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

bool gfx_blitter_busy(void)
{
    return (*CONS32_BLIT_STATUS & CONS32_BLIT_BUSY) != 0;
}

/* The caller holds IE off through the batch. A latched routing change is possible only
 * if the requested and active modes differ. An outstanding flip can still retire. */
bool gfx_epoch_current(void)
{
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

Cons32DeviceStatus gfx_guard(bool blit)
{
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

Cons32DeviceStatus gfx_start_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color)
{
    Cons32DeviceStatus status = gfx_guard(true);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    if (source) {
        *CONS32_BLIT_SRC = source->base;
        *CONS32_BLIT_SRC_XY = source->xy;
        *CONS32_BLIT_SRC_STRIDE = source->stride;
    }
    *CONS32_BLIT_DST = destination->base;
    *CONS32_BLIT_DST_XY = destination->xy;
    *CONS32_BLIT_DST_STRIDE = destination->stride;
    *CONS32_BLIT_SIZE = size;
    *CONS32_BLIT_COLOR = color;
    *CONS32_BLIT_START = operation;
    if (CONS32_BLIT_RESULT(*CONS32_BLIT_STATUS) != 0) {
        return CONS32_DEVICE_CONFLICT;
    }

    return CONS32_DEVICE_OK;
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
