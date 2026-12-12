/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_extension_internal.h"

/* The Graphics V2 register page F005C300-F005C3FF (peripherals v14). Offsets are from F005C000.
 * Every register takes aligned full-word accesses. */
#define GFX_VERSION_REG UINT32_C(0x300)
#define GFX_CONTROL_REG UINT32_C(0x304)
#define GFX_STATUS_REG UINT32_C(0x308)
#define COMMIT_REG UINT32_C(0x30c)
#define COUNTERS_BASE UINT32_C(0x310)
#define COUNTERS_END UINT32_C(0x338)
#define UPLOAD_BASE UINT32_C(0x340)
#define UPLOAD_END UINT32_C(0x358)
#define UPLOAD_CONTROL_REG UINT32_C(0x348)
#define SIZES_BASE UINT32_C(0x360)
#define SIZES_END UINT32_C(0x370)
#define GFX_VERSION UINT32_C(2)

static bool register_mapped(uint32_t offset)
{
    return (offset & 3u) == 0 && ((offset >= GFX_VERSION_REG && offset < COUNTERS_END) ||
                                  (offset >= UPLOAD_BASE && offset < UPLOAD_END) ||
                                  (offset >= SIZES_BASE && offset < SIZES_END));
}

static uint32_t status(const uint8_t *state)
{
    return gfx2_word(state, GFX2_FRAME_STATE) | gfx2_word(state, GFX2_COMMIT_STATE) << 4 |
           gfx2_word(state, GFX2_DEFERRED) << 8 | gfx2_word(state, GFX2_RASTER_FRONT) << 12 |
           gfx2_word(state, GFX2_SCENE_FRONT) << 13;
}

static uint64_t register_read(const uint8_t *state, uint32_t offset)
{
    switch (offset) {
    case GFX_VERSION_REG:
        return CONS32_BUS_READY | GFX_VERSION;
    case GFX_CONTROL_REG:
        return CONS32_BUS_READY | gfx2_word(state, GFX2_CONTROL);
    case GFX_STATUS_REG:
        return CONS32_BUS_READY | status(state);
    case COMMIT_REG:
        return BUS_REFUSAL(DIRECTION);
    }
    if (offset >= UPLOAD_BASE && offset < UPLOAD_END) {
        return CONS32_BUS_READY | gfx2_upload_read(state, offset);
    }
    if (offset >= SIZES_BASE) {
        return CONS32_BUS_READY | reg_read(state, TRAM_INPUT_BYTES + (offset - SIZES_BASE) / 4);
    }
    /* COMMIT_SEQ to UPLOAD_REFUSALS hold Graphics V2 words 6 to 15 in register order. */
    return CONS32_BUS_READY | gfx2_word(state, GFX2_COMMIT_SEQ + (offset - COUNTERS_BASE) / 4);
}

/* A side-effect-free read for host inspection: false for COMMIT and unmapped offsets. */
bool gfx2_register_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    if (!register_mapped(offset) || offset == COMMIT_REG || offset == UPLOAD_CONTROL_REG) {
        return false;
    }
    *value = (uint32_t)register_read(state, offset);
    return true;
}

uint64_t gfx2_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                              uint32_t lanes)
{
    if (!register_mapped(offset)) {
        return BUS_FAILURE;
    }
    if (offset >= UPLOAD_BASE && offset < UPLOAD_END) {
        return gfx2_upload_register(state, offset, write, data, lanes);
    }
    if (lanes != 15) {
        return BUS_REFUSAL(WIDTH);
    }
    if (!write) {
        return register_read(state, offset);
    }
    if (offset == COMMIT_REG) {
        return gfx2_commit_write(state, data);
    }
    if (offset != GFX_CONTROL_REG) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (data & ~(GFX2_CONTROL_STOP | GFX2_CONTROL_ONCE)) {
        return BUS_REFUSAL(VALUE);
    }
    gfx2_word_write(state, GFX2_CONTROL, data);
    return CONS32_BUS_READY;
}

/* The V1 registers peripherals v14 keeps. Every other V1 offset below 300 is retired. */
bool gfx2_v1_register_kept(uint32_t offset)
{
    return offset == 0x008 || offset == 0x010 || (offset >= 0x080 && offset <= 0x090) ||
           offset == VIDEO_DISPLAY_COPPER_REG || offset == VIDEO_DISPLAY_COPPER_STATUS_REG ||
           offset == VIDEO_GRAPHICS_RELEASE_REG || (offset >= 0x0f0 && offset <= 0x0f8) ||
           (offset >= 0x200 && offset < GFX2_PAGE_BASE);
}

/* GRAPHICS_RELEASE keeps its v12 effect on the Display Copper and, in its bus transaction, sets
 * STOP, clears ONCE and discards the commit (peripherals v14, Stopping). A frame in flight still
 * completes and is published. An open upload is aborted too. */
uint64_t gfx2_graphics_release(uint8_t *state, uint32_t value)
{
    if (value != 1) {
        return BUS_REFUSAL(VALUE);
    }
    video_extension_write(state, VIDEO_DISPLAY_COPPER_SELECT, 0);
    gfx2_word_write(state, GFX2_CONTROL, GFX2_CONTROL_STOP);
    gfx2_commit_release(state);
    gfx2_upload_abort(state);
    return CONS32_BUS_READY;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
