/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_extension_internal.h"

#include "video_internal.h"

#define VIDEO_MAP_BYTES UINT32_C(32768)

static const VideoSurfaceRegion surfaces[] = {
    [VIDEO_SURFACE_NONE] = {0, 0},
    [VIDEO_SURFACE_640_DIRECT] = {0, CONS32_FRAME_BYTES},
    [VIDEO_SURFACE_640_PAGE0] = {CONS32_RASTER_640_PAGE0_OFFSET, CONS32_FRAME_BYTES},
    [VIDEO_SURFACE_640_PAGE1] = {CONS32_RASTER_640_PAGE1_OFFSET, CONS32_FRAME_BYTES},
    [VIDEO_SURFACE_1024_DIRECT] = {CONS32_HIRES_OFFSET, CONS32_HIRES_BYTES},
    [VIDEO_SURFACE_1024_PAGE0] = {CONS32_RASTER_1024_PAGE0_OFFSET, CONS32_HIRES_BYTES},
    [VIDEO_SURFACE_1024_PAGE1] = {CONS32_RASTER_1024_PAGE1_OFFSET, CONS32_HIRES_BYTES},
    [VIDEO_SURFACE_TILE] = {CONS32_TILE_OFFSET, CONS32_MAP_OFFSET - CONS32_TILE_OFFSET},
    [VIDEO_SURFACE_BG0] = {CONS32_MAP_OFFSET, VIDEO_MAP_BYTES},
    [VIDEO_SURFACE_BG1] = {CONS32_MAP_OFFSET + VIDEO_MAP_BYTES, VIDEO_MAP_BYTES},
    [VIDEO_SURFACE_SCRATCH] = {CONS32_BLIT_SCRATCH_OFFSET, CONS32_BLIT_SCRATCH_BYTES},
};

VideoSurfaceRegion video_surface_region(enum video_surface surface)
{
    if ((uint32_t)surface >= sizeof(surfaces) / sizeof(surfaces[0])) {
        return surfaces[VIDEO_SURFACE_NONE];
    }
    return surfaces[surface];
}

enum video_surface video_raster_surface(const uint8_t *state, bool hires, bool front)
{
    uint32_t bit = 1u << hires;
    if (!(video_extension_read(state, VIDEO_BUFFER_ACTIVE) & bit)) {
        return hires ? VIDEO_SURFACE_1024_DIRECT : VIDEO_SURFACE_640_DIRECT;
    }

    bool page = (video_extension_read(state, VIDEO_BUFFER_FRONT) & bit) != 0;
    if (!front) {
        page = !page;
    }
    return hires ? (page ? VIDEO_SURFACE_1024_PAGE1 : VIDEO_SURFACE_1024_PAGE0)
                 : (page ? VIDEO_SURFACE_640_PAGE1 : VIDEO_SURFACE_640_PAGE0);
}

enum video_surface video_surface_resolve(const uint8_t *state, uint32_t address, uint32_t *offset)
{
    static const struct {
        uint32_t base;
        enum video_surface surface;
    } windows[] = {
        {CONS32_MMIO_BASE, VIDEO_SURFACE_640_DIRECT},
        {CONS32_GFX_BASE, VIDEO_SURFACE_1024_DIRECT},
        {0xf0200000, VIDEO_SURFACE_TILE},
        {0xf0240000, VIDEO_SURFACE_BG0},
        {0xf0248000, VIDEO_SURFACE_BG1},
        {CONS32_BLIT_SCRATCH_BASE, VIDEO_SURFACE_SCRATCH},
    };

    for (uint32_t n = 0; n < sizeof(windows) / sizeof(windows[0]); n++) {
        if (address < windows[n].base) {
            continue;
        }
        uint32_t relative = address - windows[n].base;
        enum video_surface surface = windows[n].surface;
        if (relative >= video_surface_region(surface).bytes) {
            continue;
        }
        *offset = relative;
        if (surface == VIDEO_SURFACE_640_DIRECT || surface == VIDEO_SURFACE_1024_DIRECT) {
            return video_raster_surface(state, surface == VIDEO_SURFACE_1024_DIRECT, false);
        }
        return surface;
    }
    return VIDEO_SURFACE_NONE;
}

/* The Blitter's operand locks: every CPU access to its physical destination, and CPU writes to
 * its physical source, until the bus transaction of its completion edge (peripherals v10). */
static bool blit_locked(const uint8_t *state, enum video_surface surface, bool write)
{
    if (video_extension_read(state, VIDEO_BLIT_REMAINING) == 0) {
        return false;
    }
    return surface == video_extension_read(state, VIDEO_BLIT_ACTIVE_DST) ||
           (write && surface == video_extension_read(state, VIDEO_BLIT_ACTIVE_SRC));
}

bool video_surface_blit_claimed(const uint8_t *state, enum video_surface surface)
{
    return blit_locked(state, surface, true);
}

static uint64_t surface_refusal(const uint8_t *state, enum video_surface surface, bool write)
{
    if (!write) {
        return 0;
    }
    if (surface >= VIDEO_SURFACE_TILE && surface <= VIDEO_SURFACE_BG1) {
        return video_read(state, VIDEO_STATE) == VIDEO_BUSY ? BUS_REFUSAL(LOCKED) : 0;
    }

    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING);
    bool sealed = ((pending & 1) && surface == video_raster_surface(state, false, false)) ||
                  ((pending & 2) && surface == video_raster_surface(state, true, false));
    return sealed ? BUS_REFUSAL(SEALED) : 0;
}

uint64_t video_surface_transfer(uint8_t *state, enum video_surface surface, uint32_t offset,
                                bool write, uint32_t data, uint32_t lanes)
{
    VideoSurfaceRegion region = video_surface_region(surface);
    if (offset >= region.bytes) {
        return BUS_FAILURE;
    }
    if (blit_locked(state, surface, write)) {
        /* This access has no effects. Legacy entry points report an ordinary wait. */
        return CONS32_BUS_LOCK_WAIT;
    }
    uint64_t refusal = surface_refusal(state, surface, write);
    if (refusal != 0) {
        return refusal;
    }
    return device_transfer_bytes(state + region.offset + offset, write, data, lanes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
