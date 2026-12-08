#include "internal.h"

#include <cons32_block.h>

/* gfx_raster_copy (spec/abi/libgfx-v2.md#copying-ram-to-the-raster): copies a rectangle of bytes
 * from RAM to a hardware session's raster, the draw page of a buffered one, with MOVER. A copy of
 * 320 x 240 runs for about 200,000 edges, far past the interrupt-mask limit, so it goes in bands
 * of at most RASTER_COPY_BAND bytes. Each band checks the session's route with interrupts off and
 * copies in the same span, so a borrow of the screen, or any other change of route, that lands
 * between two bands stops the copy with CONFLICT before it writes another byte. */

#define RASTER_COPY_BAND 2048u /* about 5,300 edges of MOVER to the draw page */

static bool copy_valid(int32_t x, int32_t y, const uint8_t *source, uint32_t stride,
                       uint32_t width, uint32_t height)
{
    if (x < 0 || y < 0 || width > gfx_state.width || height > gfx_state.height ||
        (uint32_t)x > gfx_state.width - width || (uint32_t)y > gfx_state.height - height) {
        return false;
    }
    if (width == 0 || height == 0) {
        return true;
    }
    return stride >= width && gfx_input_pointer(source, (height - 1u) * stride + width);
}

/* One band of rows, its route check and its MOVER in one span with interrupts off. */
static Cons32DeviceStatus copy_band(int32_t x, int32_t y, const uint8_t *source, uint32_t stride,
                                    uint32_t width, uint32_t rows)
{
    Cons32Rect rect;
    uint32_t left = 0;
    uint32_t enabled = gfx_irq_save();
    Cons32DeviceStatus status = gfx_guard(false);

    if (status == CONS32_DEVICE_OK) {
        cons32_rect_set(&rect, (void *)gfx_pixel_address(x, y), source, gfx_state.width, stride,
                        width, rows);
        left = (uint32_t)cons32_copy_rect(&rect);
    }
    gfx_irq_restore(enabled);
    if (status == CONS32_DEVICE_PENDING && enabled == 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (status == CONS32_DEVICE_PENDING) {
        gfx_wait(gfx_state.job.wait);
    }
    return status == CONS32_DEVICE_OK && left != 0 ? CONS32_DEVICE_REFUSED : status;
}

Cons32DeviceStatus gfx_raster_copy(int32_t x, int32_t y, const uint8_t *source, uint32_t stride,
                                   uint32_t width, uint32_t height)
{
    Cons32DeviceStatus status = gfx_idle();
    uint32_t band;
    uint32_t row = 0;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (gfx_state.pane) {
        return CONS32_GFX_REFUSED;
    }
    if (!copy_valid(x, y, source, stride, width, height)) {
        return CONS32_DEVICE_INVALID;
    }
    band = width == 0 ? 1u : RASTER_COPY_BAND / width;
    band = band == 0 ? 1u : band;
    while (row < height) {
        uint32_t rows = height - row < band ? height - row : band;
        status = copy_band(x, y + (int32_t)row, source + row * stride, stride, width, rows);
        if (status == CONS32_DEVICE_OK) {
            row += rows;
        } else if (status != CONS32_DEVICE_PENDING) {
            return status;
        }
    }
    return CONS32_DEVICE_OK;
}
