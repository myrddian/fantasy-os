#include "internal.h"

static uint32_t span_batch(uint32_t address, uint32_t length)
{
    uint32_t align = address & 3u;
    if (align != 0 && length > 4u - align) {
        return 4u - align;
    }
    if (length > 4u * GFX_BATCH) {
        return 4u * GFX_BATCH;
    }
    return length >= 4u ? length & ~3u : length;
}

/* The synchronous scalar path keeps validation and progress bookkeeping outside
 * the inner loop. Each protected batch touches at most 32 aligned raster words. */
static Cons32DeviceStatus fill_scalar(const GfxBox *bounds, uint32_t color)
{
    for (int32_t y = bounds->top; y < bounds->bottom; y++) {
        uint32_t address = gfx_pixel_address(bounds->left, y);
        uint32_t remaining = (uint32_t)(bounds->right - bounds->left);
        while (remaining != 0) {
            uint32_t count = span_batch(address, remaining);
            uint32_t enabled = gfx_irq_save();
            Cons32DeviceStatus status = gfx_guard(false);
            if (status == CONS32_DEVICE_OK) {
                gfx_span(address, count, color);
            }
            gfx_irq_restore(enabled);
            if (status == CONS32_DEVICE_PENDING && enabled != 0) {
                gfx_wait(gfx_state.job.wait);
            }
            if (status < 0) {
                return status;
            }
            if (status == CONS32_DEVICE_OK) {
                address += count;
                remaining -= count;
            }
        }
    }
    return CONS32_DEVICE_OK;
}

/* Starts one fill band, waiting while the Blitter or renderer is busy. */
static Cons32DeviceStatus start_band(int32_t left, int32_t top, uint32_t width, uint32_t rows,
                                     uint32_t color)
{
    GfxSurface surface = gfx_raster_surface();
    GfxOperand destination = gfx_operand(&surface, left, top);
    Cons32DeviceStatus status;
    do {
        uint32_t enabled = gfx_irq_save();
        status = gfx_start_blit(CONS32_BLIT_FILL, NULL, &destination, CONS32_PACK_XY(width, rows),
                                color);
        gfx_irq_restore(enabled);
        if (status == CONS32_DEVICE_PENDING && enabled != 0) {
            gfx_wait(gfx_state.job.wait);
        }
    } while (status == CONS32_DEVICE_PENDING);
    return status;
}

/* Bands of at most GFX_BAND_EDGES, each started once the previous one retires. */
static Cons32DeviceStatus fill_buffered(const GfxBox *bounds, uint32_t color)
{
    uint32_t width = (uint32_t)(bounds->right - bounds->left);
    Cons32DeviceStatus status = CONS32_DEVICE_OK;
    for (int32_t top = bounds->top; top < bounds->bottom && status == CONS32_DEVICE_OK;) {
        uint32_t rows = gfx_band_rows(width, (uint32_t)(bounds->bottom - top), 1u);
        status = start_band(bounds->left, top, width, rows, color);
        top += (int32_t)rows;
    }

    if (status != CONS32_DEVICE_OK) {
        return status;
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

Cons32DeviceStatus gfx_fill(int32_t x, int32_t y, uint32_t width, uint32_t height, uint32_t color)
{
    if (!gfx_area_valid(x, y, width, height) || color > 255u) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = gfx_idle();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    GfxBox original = gfx_box(x, y, width, height);
    GfxBox clipped = gfx_intersect(&original, &gfx_state.clip);
    if (gfx_empty(&clipped)) {
        return CONS32_DEVICE_OK;
    }
    uint32_t columns = (uint32_t)(clipped.right - clipped.left);
    uint32_t rows = (uint32_t)(clipped.bottom - clipped.top);
    if (gfx_state.route && (columns * rows >= GFX_BLIT_FILL_THRESHOLD || columns >= 32u)) {
        return fill_buffered(&clipped, color);
    }
    return fill_scalar(&clipped, color);
}
