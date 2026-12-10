/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_video.h"

#include "../devices/video_internal.h"
#include "../devices/video_list_queue.h"
#include "../devices/video_stage.h"
#include "list_internal.h"
#include "list_system_console.h"

enum {
    RASTER_REG = 0x010,
    GLYPH_CONTROL_REG = 0x0f0,
    BLIT_QUEUE_REG = 0x108,
};

static bool glyph_storage(uint32_t address)
{
    return address - CONS32_GLYPH_MAP_BASE < CONS32_GLYPH_MAP_BYTES ||
           address - CONS32_GLYPH_RAM_BASE < CONS32_GLYPH_RAM_BYTES;
}

static uint32_t surface_bit(uint32_t surface)
{
    return surface == VIDEO_SURFACE_640_PAGE0 || surface == VIDEO_SURFACE_640_PAGE1     ? 1
           : surface == VIDEO_SURFACE_1024_PAGE0 || surface == VIDEO_SURFACE_1024_PAGE1 ? 2
                                                                                        : 0;
}

uint32_t list_video_draw_pins(const ListEngine *engine)
{
    uint32_t pins = 0;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        uint32_t surface = engine->channels[i].draw_surface;
        if (surface_bit(surface) != 0) {
            pins |= 1u << surface;
        }
    }
    return pins;
}

bool list_video_glyph_claimed(const ListEngine *engine)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        if ((engine->channels[i].flags & LIST_GLYPH_CLAIM) != 0) {
            return true;
        }
    }
    return false;
}

static bool draw_available(const uint8_t *state, uint32_t bit)
{
    uint32_t active = video_extension_read(state, VIDEO_BUFFER_ACTIVE);
    uint32_t requested = video_extension_read(state, VIDEO_BUFFER_REQUESTED);
    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING);
    return (((active ^ requested) | pending) & bit) == 0;
}

static uint64_t draw_access(ListEngine *engine, const uint8_t *state, uint32_t channel_index,
                            enum video_surface surface)
{
    ListChannel *channel = &engine->channels[channel_index];
    uint32_t bit = surface_bit(surface);
    if (bit == 0) {
        return BUS_REFUSAL(VALUE);
    }
    if (!draw_available(state, bit)) {
        return BUS_REFUSAL(BUSY);
    }
    if (video_surface_blit_claimed(state, surface)) {
        return BUS_REFUSAL(LOCKED);
    }
    if (channel->draw_surface != 0) {
        return channel->draw_surface == surface ? 0 : BUS_REFUSAL(BUSY);
    }
    if ((list_video_draw_pins(engine) & (1u << surface)) != 0) {
        return BUS_REFUSAL(BUSY);
    }
    channel->draw_surface = surface;
    return 0;
}

static bool video_glyph_idle(const uint8_t *state)
{
    return (video_read(state, VIDEO_GLYPH_CONTROL) & 1u) == 0 &&
           (video_read(state, VIDEO_DISPLAY_GLYPH_CONTROL) & 1u) == 0 &&
           (video_extension_read(state, VIDEO_DISPLAY_COPPER_SELECT) & 1u) == 0 &&
           (video_extension_read(state, VIDEO_DISPLAY_COPPER_EFFECTIVE) & 1u) == 0 &&
           (!video_list_read(state, VIDEO_LIST_STAGE_ARMED) || !video_stage_enables_glyph(state));
}

static uint64_t glyph_access(ListEngine *engine, const uint8_t *state, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    bool claimed = (channel->flags & LIST_GLYPH_CLAIM) != 0;
    if (!video_glyph_idle(state) || (!claimed && list_video_glyph_claimed(engine)) ||
        list_console_glyph_claimed(engine)) {
        return BUS_REFUSAL(BUSY);
    }
    channel->flags |= LIST_GLYPH_CLAIM;
    return 0;
}

static bool copper_selected(const uint8_t *state, uint32_t address)
{
    uint32_t slot = (address - CONS32_COPPER_BANK_BASE) / CONS32_COPPER_BANK_BYTES;
    uint32_t select = 1u | ((slot & 1u) << 1);
    enum video_extension_word pending =
        slot < 2 ? VIDEO_SCENE_COPPER_SELECT : VIDEO_DISPLAY_COPPER_SELECT;
    enum video_extension_word active =
        slot < 2 ? VIDEO_SCENE_COPPER_EFFECTIVE : VIDEO_DISPLAY_COPPER_EFFECTIVE;
    return video_extension_read(state, pending) == select ||
           video_extension_read(state, active) == select;
}

static uint32_t raster_mask(uint32_t pins)
{
    uint32_t mask =
        (pins & ((1u << VIDEO_SURFACE_640_PAGE0) | (1u << VIDEO_SURFACE_640_PAGE1))) != 0;
    if ((pins & ((1u << VIDEO_SURFACE_1024_PAGE0) | (1u << VIDEO_SURFACE_1024_PAGE1))) != 0) {
        mask |= 2;
    }
    return mask;
}

static bool draw_register_locked(const uint8_t *state, uint32_t reg, uint32_t value, uint32_t pins)
{
    if (pins == 0) {
        return false;
    }
    switch (reg) {
    case RASTER_REG:
        return value <= 1 && value != video_read(state, VIDEO_RASTER);
    case VIDEO_BUFFER_CONTROL_REG:
        return value <= 3 && ((value ^ video_extension_read(state, VIDEO_BUFFER_REQUESTED)) &
                              raster_mask(pins)) != 0;
    case VIDEO_FLIP_REG:
        return value <= 3 && (value & raster_mask(pins)) != 0;
    case VIDEO_BLIT_START_REG:
        return value >= VIDEO_BLIT_COPY && value <= VIDEO_BLIT_LINE &&
               video_list_blit_pinned(state, value, pins);
    case BLIT_QUEUE_REG:
        return video_blit_queue_address_valid(value);
    default:
        return false;
    }
}

static bool glyph_configuration(uint32_t address, uint32_t value)
{
    return (address == CONS32_VIDEO_BASE + GLYPH_CONTROL_REG && video_glyph_control_valid(value) &&
            (value & 1u)) ||
           (address == CONS32_VIDEO_BASE + VIDEO_DISPLAY_COPPER_REG && value <= 3 && (value & 1u));
}

/* The guards both machines share: glyph configuration, Display Copper bank locks and the glyph
 * memories. A V1 machine continues to its surface guards when this returns 0 for a non-glyph
 * address. */
static uint64_t shared_list_access(ListEngine *engine, const uint8_t *state,
                                   const ListRequest *request)
{
    uint32_t address = request->address;
    if (request->command == CONS32_BUS_WRITE && glyph_configuration(address, request->data) &&
        list_video_glyph_claimed(engine)) {
        return BUS_REFUSAL(BUSY);
    }
    if (address - CONS32_COPPER_BANK_BASE < 4 * CONS32_COPPER_BANK_BYTES &&
        copper_selected(state, address)) {
        return BUS_REFUSAL(LOCKED);
    }
    return glyph_storage(address) ? glyph_access(engine, state, request->channel) : 0;
}

uint64_t list_video_bus_list(ListEngine *engine, uint8_t *state, const ListRequest *request)
{
    uint32_t address = request->address;
    uint32_t reg = address - CONS32_VIDEO_BASE;
    bool write = request->command == CONS32_BUS_WRITE;
    ListChannel *channel = &engine->channels[request->channel];
    if ((channel->config.authority & LIST_GRAPHICS) == 0) {
        return 0;
    }
    VideoListOwner owner = {request->channel + 1, request->generation};
    if (write && address - LIST_STAGE_BASE < 4 * LIST_STAGE_WORDS) {
        return video_stage_write(state, owner, (address - LIST_STAGE_BASE) / 4, request->data);
    }
    if (graphics_is_v2(state)) {
        /* Validation fails every other V2 target before the bus; the Blitter queue, draw pins
         * and surfaces are V1 state and are not consulted. */
        return shared_list_access(engine, state, request);
    }
    if (write && reg == BLIT_QUEUE_REG) {
        if (list_video_draw_pins(engine) != 0) {
            return BUS_REFUSAL(BUSY);
        }
        return video_list_queue_start(state, owner, channel->config.graphics_base,
                                      channel->config.graphics_bytes, request->data);
    }
    if (video_list_queue_blocks_write(state, address)) {
        return BUS_REFUSAL(BUSY);
    }
    uint64_t shared = shared_list_access(engine, state, request);
    if (shared != 0 || glyph_storage(address)) {
        return shared;
    }
    if (address - CONS32_MMIO_BASE < CONS32_FRAME_BYTES ||
        address - CONS32_GFX_BASE < CONS32_HIRES_BYTES) {
        uint32_t offset;
        return draw_access(engine, state, request->channel,
                           video_surface_resolve(state, address, &offset));
    }
    return 0;
}

uint64_t list_video_bus_cpu(ListEngine *engine, uint8_t *state, uint32_t address, uint32_t value,
                            uint32_t lanes)
{
    if ((address & 3u) || lanes == 0 || lanes > 15) {
        return 0;
    }
    if (address >= CONS32_GFX_BASE && address < CONS32_GFX_END) {
        return video_stage_blocks_write(state, address) ||
                       (!graphics_is_v2(state) && video_list_queue_blocks_write(state, address))
                   ? BUS_REFUSAL(BUSY)
                   : 0;
    }
    if (lanes != 15) {
        return 0;
    }
    uint32_t reg = address - CONS32_VIDEO_BASE;
    if (reg >= 0x300) {
        return 0;
    }
    if (reg == VIDEO_GRAPHICS_RELEASE_REG && value == 1) {
        for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
            ListChannel *channel = &engine->channels[i];
            if ((channel->config.authority & LIST_GRAPHICS) != 0 && list_channel_active(channel)) {
                list_terminal(engine, i, LIST_CANCELLED, 0, 0);
            }
        }
        return 0;
    }
    bool blit_start =
        reg == VIDEO_BLIT_START_REG && value >= VIDEO_BLIT_COPY && value <= VIDEO_BLIT_LINE;
    bool queue_start = reg == BLIT_QUEUE_REG && video_blit_queue_address_valid(value);
    if (graphics_is_v2(state)) {
        /* The Blitter queue and draw pins are V1 state: only the stage and glyph guards apply. */
        return video_stage_blocks_write(state, address) ||
                       (glyph_configuration(address, value) && list_video_glyph_claimed(engine))
                   ? BUS_REFUSAL(BUSY)
                   : 0;
    }
    if (video_stage_blocks_write(state, address) ||
        (glyph_configuration(address, value) && list_video_glyph_claimed(engine)) ||
        draw_register_locked(state, reg, value, list_video_draw_pins(engine)) ||
        ((blit_start || queue_start) && video_list_queue_claimed(state))) {
        return BUS_REFUSAL(BUSY);
    }
    return 0;
}

bool list_video_claims_valid(const ListEngine *engine, const uint8_t *state)
{
    uint32_t pins = 0;
    bool glyph = false;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *channel = &engine->channels[i];
        uint32_t surface = channel->draw_surface;
        bool glyph_claim = (channel->flags & LIST_GLYPH_CLAIM) != 0;
        if (!surface && !glyph_claim) {
            continue;
        }
        if ((channel->phase != LIST_PHASE_COPY_READ && channel->phase != LIST_PHASE_COPY_WRITE) ||
            !(channel->config.authority & LIST_GRAPHICS) ||
            !list_copy_valid(&channel->config, channel->desc, graphics_is_v2(state))) {
            return false;
        }
        if (glyph_claim) {
            if (surface != 0 || glyph || !glyph_storage(channel->desc[1]) ||
                !video_glyph_idle(state)) {
                return false;
            }
            glyph = true;
            continue;
        }
        uint32_t bit = surface_bit(surface);
        uint32_t offset;
        if (bit == 0 || (pins & (1u << surface)) || !draw_available(state, bit) ||
            video_surface_resolve(state, channel->desc[1], &offset) != surface ||
            video_surface_blit_claimed(state, surface)) {
            return false;
        }
        pins |= 1u << surface;
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
