/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot_list_check.h"

#include "../devices/sound_internal.h"
#include "../devices/sound_pcm.h"
#include "../devices/video_extension_internal.h"
#include "list_internal.h"
#include "list_sample.h"

static bool cooldown_valid(const ListEngine *engine, uint64_t now)
{
    if (!engine->cooldown_valid) {
        return true;
    }
    /* A cancelled reservation keeps its cooldown. The latest possible admission
     * is sample WAIT with maximal forward distance and a zero accumulator. */
    const uint64_t increments = (uint64_t)(UINT32_MAX / 2) * SOUND_CLOCK_RATE;
    const uint64_t max_delay = (increments + CONS32_SAMPLE_RATE - 1) / CONS32_SAMPLE_RATE - 12;
    uint64_t future = engine->last_timed_edge - now;
    if (future != 0 && future <= UINT64_MAX / 2) {
        return future <= max_delay;
    }
    return now - engine->last_timed_edge < 16;
}

static bool sample_deadlines_valid(const ListEngine *engine, uint32_t mode, uint32_t now)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *job = &engine->channels[i];
        if (list_sample_waiting(job) && job->wait_mode == mode) {
            uint32_t distance = job->wait_operand - now;
            if (distance == 0 || distance > UINT32_MAX / 2) {
                return false;
            }
        }
    }
    return true;
}

bool snapshot_list_timing_valid(const Cpu *cpu, bool graphics_v2)
{
    const ListEngine *engine = &cpu->list;
    uint64_t now = cpu->exec.clocks;
    if (!cooldown_valid(engine, now) || !sample_deadlines_valid(engine, 5, (uint32_t)now)) {
        return false;
    }
    if (engine->timed_channel == 0) {
        return true;
    }
    const ListChannel *job = &engine->channels[engine->timed_channel - 1];
    uint32_t address = list_move_address(job->adjacent[0]);
    uint64_t age = now - engine->timed_edge;
    bool latched = cpu->list_bus.request.phase == LIST_PHASE_TIMED_MOVE;
    uint64_t future = engine->timed_edge - now;
    bool forward = future != 0 && future <= UINT64_MAX / 2;
    bool clock_target_valid = (uint32_t)engine->timed_edge == job->wait_operand &&
                              (!forward || future <= UINT32_MAX / 2);
    return (age <= 10 || (!latched && forward)) && engine->cooldown_valid &&
           engine->last_timed_edge == engine->timed_edge && engine->timed_generation == job->generation &&
           job->wait_mode == list_argument(job->pair[0]) && job->wait_operand == job->pair[1] &&
           (job->config.authority & LIST_SOUND) != 0 && list_opcode(job->adjacent[0]) == LIST_MOVE &&
           list_move_valid(&job->config, address, graphics_v2) &&
           sound_voice_value_valid((address & 0x3fu) / 4, job->adjacent[1]) &&
           (job->wait_mode != 5 || clock_target_valid);
}

static bool parked_valid(const Cpu *cpu, const uint8_t *devices)
{
    const ListRequest *request = &cpu->list_bus.request;
    if (request->command == CONS32_BUS_IDLE || cpu->bus.command == CONS32_BUS_IDLE) {
        return true;
    }
    uint32_t address = cpu->bus.address;
    uint32_t offset;
    bool timed = request->phase == LIST_PHASE_TIMED_MOVE;
    bool critical = request->phase == LIST_PHASE_PCM_READ && sound_pcm_occupancy(devices) < 64;
    return (timed || critical) && (address & 3u) == 0 &&
           cpu->bus.waited >= (address >= CONS32_GFX_BASE ? 2u : 1u) &&
           video_surface_resolve(devices, address, &offset) != VIDEO_SURFACE_NONE;
}

static bool timed_sample_valid(const Cpu *cpu, const uint8_t *devices)
{
    if (cpu->list.timed_channel == 0) {
        return true;
    }
    const ListChannel *job = &cpu->list.channels[cpu->list.timed_channel - 1];
    if (job->wait_mode != 6) {
        return true;
    }
    uint32_t distance = job->wait_operand - sound_pcm_sample(devices);
    if (distance == 0 || distance > UINT32_MAX / 2) {
        return false;
    }
    uint64_t increments = (uint64_t)distance * SOUND_CLOCK_RATE -
                          sound_read(devices, SOUND_ACCUMULATOR);
    uint64_t remaining = (increments + CONS32_SAMPLE_RATE - 1) / CONS32_SAMPLE_RATE;
    return cpu->list.timed_edge + 12 - cpu->exec.clocks == remaining;
}

bool snapshot_list_timing_devices_valid(const Cpu *cpu, const uint8_t *devices)
{
    return parked_valid(cpu, devices) && timed_sample_valid(cpu, devices) &&
           sample_deadlines_valid(&cpu->list, 6, sound_pcm_sample(devices));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
