/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_system_disk.h"

#include "../devices/disk.h"
#include "../devices/internal.h"
#include "list_internal.h"

#define SECTOR_WORDS (CONS32_SECTOR_BYTES / UINT32_C(4))

static uint32_t disk_owner(const ListEngine *engine)
{
    for (uint32_t index = 0; index < LIST_CHANNEL_COUNT; index++) {
        const ListChannel *job = &engine->channels[index];
        if (job->system_kind == LIST_SYSTEM_DISK && list_channel_active(job)) {
            return index + 1;
        }
    }
    return 0;
}

static bool disk_config_valid(const ListConfig *config, uint32_t ram_bytes)
{
    return config->authority == LIST_AUTHORITY_DISK &&
           config->list_base == 0 && config->list_count == 0 &&
           config->desc_base == 0 && config->desc_count == 0 &&
           config->graphics_base == 0 && config->graphics_bytes == 0 &&
           config->system_target < CONS32_SECTOR_COUNT &&
           config->data_bytes == CONS32_SECTOR_BYTES && (config->data_base & 3u) == 0 &&
           list_range(0, ram_bytes, config->data_base, CONS32_SECTOR_BYTES);
}

static bool overlaps_commands(const ListEngine *engine, uint32_t index)
{
    for (uint32_t other = 0; other < LIST_CHANNEL_COUNT; other++) {
        const ListChannel *job = &engine->channels[other];
        if (other != index && list_channel_active(job) &&
            list_config_conflicts(&engine->channels[index].config, &job->config)) {
            return true;
        }
    }
    return false;
}

uint64_t list_disk_start(ListEngine *engine, uint8_t *devices, uint32_t index, uint32_t ram_bytes)
{
    ListChannel *job = &engine->channels[index];
    if (list_channel_active(job)) {
        return BUS_REFUSAL(BUSY);
    }
    if (!disk_config_valid(&job->config, ram_bytes) || !devices) {
        return BUS_REFUSAL(VALUE);
    }
    if (disk_owner(engine) || overlaps_commands(engine, index)) {
        return BUS_REFUSAL(BUSY);
    }
    uint64_t reply = disk_start_read(devices, job->config.system_target);
    if (reply != CONS32_BUS_READY) {
        return reply;
    }
    uint32_t generation = job->generation + 1;
    *job = (ListChannel){
        .config = job->config, .generation = generation ? generation : 1,
        .state = LIST_WAITING, .phase = LIST_PHASE_DISK_WAIT,
        .pair = {UINT32_C(0x30000000), 0}, .flags = LIST_WORD0 | LIST_WORD1,
        .desc_read = 4, .desc = {job->config.data_base, DISK_BASE, SECTOR_WORDS, 1},
        .system_kind = LIST_SYSTEM_DISK,
    };
    return CONS32_BUS_READY;
}

bool list_disk_descriptor_valid(const ListChannel *job)
{
    return job->system_kind == LIST_SYSTEM_DISK && job->config.authority == LIST_AUTHORITY_DISK &&
           job->config.data_bytes == CONS32_SECTOR_BYTES && (job->config.data_base & 3u) == 0 &&
           job->desc_read == 4 && job->desc[0] == job->config.data_base &&
           job->desc[1] == DISK_BASE && job->desc[2] == SECTOR_WORDS && job->desc[3] == 1;
}

void list_disk_tick(ListEngine *engine, const uint8_t *devices)
{
    uint32_t owner = disk_owner(engine);
    if (owner == 0) {
        return;
    }
    ListChannel *job = &engine->channels[owner - 1];
    if (job->phase != LIST_PHASE_DISK_WAIT) {
        return;
    }
    uint32_t lba = job->config.system_target;
    if (disk_read_matches(devices, lba, DISK_COMPLETE)) {
        job->phase = LIST_PHASE_COPY_READ;
        job->state = LIST_RUNNING;
    } else if (!disk_read_matches(devices, lba, DISK_BUSY)) {
        list_terminal(engine, owner - 1, LIST_ERROR, LIST_ENDPOINT, DISK_STATUS_ADDRESS);
    }
}

bool list_disk_cpu_write_locked(const ListEngine *engine, uint32_t address, uint32_t lanes)
{
    bool disk_word = (address & 3u) == 0 && lanes != 0 && lanes <= 15 &&
                     list_range(DISK_BASE, CONS32_SECTOR_BYTES, address, 4);
    bool disk_register = lanes == 15 &&
                         (address == DISK_LBA_ADDRESS || address == DISK_COMMAND_ADDRESS);
    return (disk_word || disk_register) && disk_owner(engine) != 0;
}

uint64_t list_disk_read_word(const ListEngine *engine, uint8_t *devices, const ListRequest *request)
{
    uint32_t owner = disk_owner(engine);
    if (!owner || request->channel != owner - 1 || request->command != CONS32_BUS_READ ||
        request->lanes != 15 || request->phase != LIST_PHASE_COPY_READ) {
        return BUS_FAILURE;
    }
    const ListChannel *job = &engine->channels[owner - 1];
    if (job->generation != request->generation || job->phase != LIST_PHASE_COPY_READ ||
        !list_disk_descriptor_valid(job) || job->progress >= SECTOR_WORDS ||
        request->address != DISK_BASE + 4 * job->progress ||
        !disk_read_matches(devices, job->config.system_target, DISK_COMPLETE)) {
        return BUS_FAILURE;
    }
    return disk_buffer_access(devices, request->address, false, 0, 15);
}

static bool disk_active_valid(const ListChannel *job, const uint8_t *devices, uint32_t ram_bytes)
{
    if (!disk_config_valid(&job->config, ram_bytes) || !list_disk_descriptor_valid(job) ||
        job->pc != 0 || job->pair[0] != UINT32_C(0x30000000) || job->progress >= SECTOR_WORDS) {
        return false;
    }
    uint32_t lba = job->config.system_target;
    if (job->phase == LIST_PHASE_DISK_WAIT) {
        return job->state == LIST_WAITING && job->progress == 0 && job->copy_word == 0 &&
               disk_read_matches(devices, lba, DISK_BUSY);
    }
    return job->state == LIST_RUNNING &&
           (job->phase == LIST_PHASE_COPY_WRITE ||
            (job->phase == LIST_PHASE_COPY_READ && job->copy_word == 0)) &&
           disk_read_matches(devices, lba, DISK_COMPLETE);
}

static bool disk_terminal_valid(const ListChannel *job)
{
    if (job->phase != LIST_PHASE_INACTIVE || job->desc_read != 0 || job->copy_word != 0) {
        return false;
    }
    for (uint32_t i = 0; i < 4; i++) {
        if (job->desc[i] != 0) {
            return false;
        }
    }
    if (job->state == LIST_DONE) {
        return job->pc == 1 && job->pair[0] == 0 && job->progress == SECTOR_WORDS;
    }
    return (job->state == LIST_CANCELLED || job->state == LIST_ERROR) &&
           job->pc == 0 && job->pair[0] == UINT32_C(0x30000000) && job->progress < SECTOR_WORDS;
}

bool list_disk_state_valid(const ListEngine *engine, const uint8_t *devices, uint32_t ram_bytes)
{
    uint32_t active = 0;
    for (uint32_t index = 0; index < LIST_CHANNEL_COUNT; index++) {
        const ListChannel *job = &engine->channels[index];
        if (job->system_kind != LIST_SYSTEM_DISK) {
            continue;
        }
        if (job->generation == 0 || job->flags != (LIST_WORD0 | LIST_WORD1) ||
            job->pair[1] != 0 || job->adjacent[0] != 0 || job->adjacent[1] != 0) {
            return false;
        }
        if (list_channel_active(job)) {
            if (++active > 1 || !disk_active_valid(job, devices, ram_bytes)) {
                return false;
            }
        } else if (!disk_terminal_valid(job)) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
