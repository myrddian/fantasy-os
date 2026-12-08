/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_system_console.h"

#include "../devices/video_internal.h"
#include "../devices/video_list_storage.h"
#include "list_internal.h"
#include "list_video.h"

#define TEXT_BASE UINT32_C(0xf0057000)
#define TEXT_BYTES (CONS32_TEXT_COLUMNS * UINT32_C(2))
#define GLYPH_BYTES UINT32_C(512)
#define TEXT_MODE_ADDRESS UINT32_C(0xf0056000)

static uint32_t console_owner(const ListEngine *engine)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *job = &engine->channels[i];
        if (job->system_kind == LIST_SYSTEM_CONSOLE && list_channel_active(job)) {
            return i + 1;
        }
    }
    return 0;
}

static bool row_at(uint32_t target, uint32_t base, uint32_t bytes, uint32_t rows)
{
    uint32_t offset = target - base;
    return offset < bytes * rows && offset % bytes == 0;
}

static bool glyph_target(uint32_t target)
{
    return row_at(target, CONS32_GLYPH_MAP_BASE, GLYPH_BYTES, 96);
}

static uint32_t row_bytes(uint32_t target)
{
    if (row_at(target, TEXT_BASE, TEXT_BYTES, CONS32_TEXT_ROWS)) {
        return TEXT_BYTES;
    }
    return glyph_target(target) ? GLYPH_BYTES : 0;
}

static bool config_valid(const ListConfig *config, uint32_t ram_bytes)
{
    return config->authority == LIST_AUTHORITY_CONSOLE &&
           config->list_base == 0 && config->list_count == 0 &&
           config->desc_base == 0 && config->desc_count == 0 &&
           config->graphics_base == 0 && config->graphics_bytes == 0 &&
           config->data_bytes != 0 && config->data_bytes == row_bytes(config->system_target) &&
           (config->data_base & 3u) == 0 &&
           list_range(0, ram_bytes, config->data_base, config->data_bytes);
}

static bool glyph_available(const ListEngine *engine, const uint8_t *devices)
{
    return !list_video_glyph_claimed(engine) &&
           !video_list_read(devices, VIDEO_LIST_STAGE_ARMED) &&
           !(video_extension_read(devices, VIDEO_DISPLAY_COPPER_SELECT) & 1u) &&
           !(video_extension_read(devices, VIDEO_DISPLAY_COPPER_EFFECTIVE) & 1u);
}

uint64_t list_console_start(ListEngine *engine, const uint8_t *devices, uint32_t index,
                            uint32_t ram_bytes)
{
    ListChannel *job = &engine->channels[index];
    if (list_channel_active(job)) {
        return BUS_REFUSAL(BUSY);
    }
    if (!devices || !config_valid(&job->config, ram_bytes)) {
        return BUS_REFUSAL(VALUE);
    }
    if (console_owner(engine) ||
        (glyph_target(job->config.system_target) && !glyph_available(engine, devices))) {
        return BUS_REFUSAL(BUSY);
    }
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *other = &engine->channels[i];
        if (i != index && list_channel_active(other) &&
            list_config_conflicts(&job->config, &other->config)) {
            return BUS_REFUSAL(BUSY);
        }
    }
    uint32_t generation = job->generation + 1;
    *job = (ListChannel){
        .config = job->config, .generation = generation ? generation : 1,
        .state = LIST_RUNNING, .phase = LIST_PHASE_COPY_READ,
        .pair = {UINT32_C(0x30000000), 0}, .flags = LIST_WORD0 | LIST_WORD1,
        .desc_read = 4, .desc = {job->config.data_base, job->config.system_target,
                                job->config.data_bytes / 4, 0},
        .system_kind = LIST_SYSTEM_CONSOLE,
    };
    return CONS32_BUS_READY;
}

bool list_console_descriptor_valid(const ListChannel *job)
{
    const ListConfig *config = &job->config;
    uint32_t bytes = row_bytes(config->system_target);
    return job->system_kind == LIST_SYSTEM_CONSOLE && config->authority == LIST_AUTHORITY_CONSOLE &&
           bytes != 0 && config->data_bytes == bytes && (config->data_base & 3u) == 0 &&
           job->desc_read == 4 && job->desc[0] == config->data_base &&
           job->desc[1] == config->system_target && job->desc[2] == bytes / 4 && job->desc[3] == 0;
}

bool list_console_glyph_claimed(const ListEngine *engine)
{
    uint32_t owner = console_owner(engine);
    return owner != 0 && glyph_target(engine->channels[owner - 1].config.system_target);
}

static bool configuration_locked(bool glyph, uint32_t address, uint32_t value)
{
    if (address == CONS32_VIDEO_BASE + 0x010) {
        return value <= 1;
    }
    if (!glyph) {
        return address == TEXT_MODE_ADDRESS && value < TEXT_MODES;
    }
    return (address >= CONS32_VIDEO_BASE + 0x0f0 && address <= CONS32_VIDEO_BASE + 0x0f8) ||
           (address == CONS32_VIDEO_BASE + VIDEO_DISPLAY_COPPER_REG && value <= 3 && (value & 1u));
}

/* A zero reply passes through to the ordinary access on this completion edge. */
uint64_t list_console_guard(ListEngine *engine, uint32_t address, uint32_t value, uint32_t lanes,
                            const ListRequest *request)
{
    if (request && request->channel >= LIST_CHANNEL_COUNT) {
        return BUS_FAILURE;
    }
    uint32_t owner = console_owner(engine);
    bool system = request && engine->channels[request->channel].system_kind == LIST_SYSTEM_CONSOLE;
    if ((address & 3u) || lanes == 0 || lanes > 15 || owner == 0) {
        return system ? BUS_FAILURE : 0;
    }
    const ListChannel *job = &engine->channels[owner - 1];
    if (system) {
        return request->channel == owner - 1 && request->generation == job->generation &&
                       request->phase == LIST_PHASE_COPY_WRITE && lanes == 15 &&
                       job->phase == LIST_PHASE_COPY_WRITE && list_console_descriptor_valid(job) &&
                       job->progress < job->desc[2] && address == job->desc[1] + 4 * job->progress &&
                       value == job->copy_word
                   ? 0
                   : BUS_FAILURE;
    }
    bool glyph = glyph_target(job->config.system_target);
    if (request == 0 && glyph && address == CONS32_VIDEO_BASE + VIDEO_GRAPHICS_RELEASE_REG &&
        value == 1 && lanes == 15) {
        list_terminal(engine, owner - 1, LIST_CANCELLED, 0, 0);
        return 0;
    }
    if (address - job->config.system_target < job->config.data_bytes) {
        return BUS_REFUSAL(BUSY);
    }
    return lanes == 15 && configuration_locked(glyph, address, value) ? BUS_REFUSAL(BUSY) : 0;
}

static bool terminal_valid(const ListChannel *job)
{
    if (job->phase != LIST_PHASE_INACTIVE || job->desc_read || job->copy_word ||
        job->desc[0] || job->desc[1] || job->desc[2] || job->desc[3]) {
        return false;
    }
    if (job->state == LIST_DONE) {
        return job->pc == 1 && job->pair[0] == 0 &&
               (job->progress == TEXT_BYTES / 4 || job->progress == GLYPH_BYTES / 4);
    }
    return (job->state == LIST_CANCELLED || job->state == LIST_ERROR) &&
           job->pc == 0 && job->pair[0] == UINT32_C(0x30000000) && job->progress < GLYPH_BYTES / 4;
}

static bool unused_fields_zero(const ListChannel *job)
{
    return !job->loop_pc && !job->loop_remaining && !job->wait_mode && !job->wait_operand &&
           !job->pcm_address && !job->pcm_capacity && !job->pcm_head && !job->pcm_tail &&
           !job->pcm_final && !job->pcm_previous_occupancy && !job->pcm_slot_reserved &&
           !job->draw_surface && !job->terminal_intent;
}

bool list_console_state_valid(const ListEngine *engine, const uint8_t *devices, uint32_t ram_bytes)
{
    uint32_t active = 0;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *job = &engine->channels[i];
        if (job->system_kind != LIST_SYSTEM_CONSOLE) {
            continue;
        }
        if (job->generation == 0 || job->flags != (LIST_WORD0 | LIST_WORD1) ||
            job->pair[1] || job->adjacent[0] || job->adjacent[1] || !unused_fields_zero(job)) {
            return false;
        }
        if (!list_channel_active(job)) {
            if (!terminal_valid(job)) {
                return false;
            }
            continue;
        }
        if (++active > 1 || !config_valid(&job->config, ram_bytes) ||
            !list_console_descriptor_valid(job) || job->pc != 0 ||
            job->pair[0] != UINT32_C(0x30000000) || job->state != LIST_RUNNING ||
            job->progress >= job->desc[2] ||
            (job->phase != LIST_PHASE_COPY_WRITE &&
             (job->phase != LIST_PHASE_COPY_READ || job->copy_word != 0)) ||
            (glyph_target(job->config.system_target) && !glyph_available(engine, devices))) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
