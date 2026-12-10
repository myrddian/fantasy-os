/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot_list_check.h"

#include "../devices/sound_pcm.h"
#include "list_internal.h"
#include "list_sample.h"
#include "list_system_console.h"
#include "list_system_disk.h"
#include "list_video.h"

static bool inactive_valid(const ListChannel *job)
{
    uint32_t pair = job->system_kind == LIST_SYSTEM_NONE ? 0 : LIST_WORD0 | LIST_WORD1;
    return job->phase == LIST_PHASE_INACTIVE && job->flags == pair &&
           (pair != 0 || !(job->pair[0] || job->pair[1])) &&
           !(job->adjacent[0] || job->adjacent[1] || job->desc_read || job->copy_word ||
             job->draw_surface || job->terminal_intent || job->loop_pc || job->loop_remaining ||
             job->wait_mode || job->wait_operand);
}

static bool pcm_job_valid(const ListChannel *job)
{
    uint32_t cap = job->pcm_capacity;
    uint32_t queued = job->pcm_tail - job->pcm_head;
    bool sealed = (job->flags & LIST_PCM_SEALED) != 0;
    return job->desc_read == 4 && list_opcode(job->pair[0]) == LIST_STREAM &&
           (job->config.authority & LIST_SOUND) != 0 && cap >= 64 && cap <= LIST_MAX_PCM_WORDS &&
           (cap & (cap - 1)) == 0 && (job->pcm_address & 3u) == 0 &&
           list_range(job->config.data_base, job->config.data_bytes, job->pcm_address, 4 * cap) &&
           job->desc[0] == job->pcm_address && job->desc[1] == cap && job->desc[3] == 0 &&
           job->desc[2] <= cap && (job->desc[2] == 0 || job->desc[2] == job->pcm_final) &&
           queued <= cap && job->pcm_previous_occupancy == queued &&
           (sealed ? job->pcm_final == job->pcm_tail
                   : job->pcm_final == 0 || (job->pcm_final <= cap && job->pcm_tail < job->pcm_final));
}

static bool ordinary_active_valid(const ListChannel *job, uint32_t ram_bytes, bool graphics_v2)
{
    if (!list_config_valid(&job->config, ram_bytes, graphics_v2) || job->pc > job->config.list_count ||
        (job->phase != LIST_PHASE_PAIR0 && job->phase != LIST_PHASE_QUEUE_DRAIN &&
         job->pc == job->config.list_count)) {
        return false;
    }
    uint32_t op = list_opcode(job->pair[0]);
    if ((job->config.authority & LIST_SAMPLE_MASK) &&
        (job->progress > job->pc / 2 ||
         (job->phase != LIST_PHASE_PAIR0 && job->phase != LIST_PHASE_PAIR1 &&
          op != LIST_END && (op != LIST_WAIT || list_argument(job->pair[0]) < 5)))) {
        return false;
    }
    switch (job->phase) {
    case LIST_PHASE_PAIR0:
        return job->state == LIST_RUNNING || (job->state == LIST_ACCEPTED && job->pc == 0);
    case LIST_PHASE_PAIR1:
    case LIST_PHASE_DECODE:
        return job->state == LIST_RUNNING;
    case LIST_PHASE_ADJACENT0:
    case LIST_PHASE_ADJACENT1:
        return job->state == LIST_WAITING && op == LIST_WAIT;
    case LIST_PHASE_WAIT:
        return job->state == (list_opcode(job->adjacent[0]) == LIST_SIGNAL ? LIST_ARMED : LIST_WAITING) &&
               op == LIST_WAIT && job->wait_mode <= 4;
    case LIST_PHASE_TIMED_MOVE:
        return job->state == LIST_ARMED && op == LIST_WAIT && job->wait_mode >= 5;
    case LIST_PHASE_SAMPLE_READ:
    case LIST_PHASE_SAMPLE_ARMED:
        return op == LIST_WAIT && job->wait_mode >= 5 &&
               job->state == (job->phase == LIST_PHASE_SAMPLE_READ ? LIST_WAITING : LIST_ARMED);
    case LIST_PHASE_DESCRIPTOR:
        return job->state == LIST_RUNNING && job->desc_read < 4 &&
               (op == LIST_COPY || op == LIST_STREAM);
    case LIST_PHASE_COPY_READ:
    case LIST_PHASE_COPY_WRITE:
        return job->state == LIST_RUNNING && op == LIST_COPY && job->desc_read == 4 &&
               list_copy_valid(&job->config, job->desc, graphics_v2) &&
               job->progress < job->desc[2];
    case LIST_PHASE_PCM_READ:
        return job->state >= LIST_STREAM_BOUND && job->state <= LIST_DRAINING && pcm_job_valid(job);
    case LIST_PHASE_PUBLISH:
        return job->state == LIST_ARMED && op == LIST_PUBLISH;
    case LIST_PHASE_QUEUE_DRAIN:
        return job->state == LIST_DRAINING && job->terminal_intent <= 2 &&
               ((job->terminal_intent == 2) == (job->error != 0));
    default:
        return false;
    }
}

static uint32_t pair_flags(uint32_t phase)
{
    if (phase == LIST_PHASE_PAIR0 || phase == LIST_PHASE_QUEUE_DRAIN) {
        return 0;
    }
    if (phase == LIST_PHASE_PAIR1) {
        return LIST_WORD0;
    }
    uint32_t pair = LIST_WORD0 | LIST_WORD1;
    if (phase == LIST_PHASE_ADJACENT1) {
        return pair | LIST_ADJACENT0;
    }
    if (phase == LIST_PHASE_WAIT || phase == LIST_PHASE_TIMED_MOVE ||
        phase == LIST_PHASE_SAMPLE_READ || phase == LIST_PHASE_SAMPLE_ARMED) {
        return pair | LIST_ADJACENT0 | LIST_ADJACENT1;
    }
    return pair;
}

static bool wait_fields_valid(const ListChannel *job)
{
    uint32_t phase = job->phase;
    if (phase == LIST_PHASE_ADJACENT0 || phase == LIST_PHASE_ADJACENT1 ||
        phase == LIST_PHASE_WAIT || phase == LIST_PHASE_TIMED_MOVE || list_sample_waiting(job)) {
        return job->wait_mode == list_argument(job->pair[0]) && job->wait_operand == job->pair[1];
    }
    return !job->wait_mode && !job->wait_operand;
}

static bool channel_fields_valid(const ListChannel *job)
{
    if (job->state > LIST_ERROR || job->phase > LIST_PHASE_SAMPLE_ARMED ||
        job->system_kind > LIST_SYSTEM_CONSOLE || job->events > LIST_EVENT_MASK ||
        job->flags > (LIST_GLYPH_CLAIM * 2 - 1) || job->error > LIST_QUEUE ||
        job->desc_read > 4 || job->pc > LIST_MAX_PAIRS || job->progress > LIST_MAX_COPY_WORDS ||
        job->pcm_slot_reserved > 1 || job->wait_mode > 6 || !wait_fields_valid(job) ||
        (job->phase != LIST_PHASE_QUEUE_DRAIN && job->terminal_intent != 0) ||
        ((job->flags & LIST_WAIT_URGENT) &&
         (job->phase != LIST_PHASE_DECODE || list_opcode(job->pair[0]) != LIST_MOVE)) ||
        (job->state == LIST_IDLE) != (job->generation == 0) ||
        (job->state == LIST_IDLE && (job->events || job->pc || job->progress ||
                                     job->system_kind != LIST_SYSTEM_NONE)) ||
        (job->state == LIST_ERROR && job->error == 0) ||
        (job->state != LIST_ERROR && job->phase != LIST_PHASE_QUEUE_DRAIN && job->error != 0) ||
        (job->error == 0 && job->error_address != 0) ||
        (job->loop_remaining == 0 && job->loop_pc != 0) ||
        (job->loop_remaining != 0 && (job->loop_pc >= job->config.list_count ||
                                     job->loop_remaining >= UINT16_MAX)) ||
        (job->phase != LIST_PHASE_COPY_WRITE && job->copy_word != 0) ||
        !list_sample_snapshot_valid(job)) {
        return false;
    }
    for (uint32_t i = job->desc_read; i < 4; i++) {
        if (job->desc[i] != 0) {
            return false;
        }
    }
    if (job->phase == LIST_PHASE_PCM_READ) {
        return true;
    }
    return !(job->pcm_address || job->pcm_capacity || job->pcm_head || job->pcm_tail ||
             job->pcm_final || job->pcm_previous_occupancy || job->pcm_slot_reserved ||
             (job->flags & LIST_PCM_SEALED));
}

static bool channel_valid(const ListChannel *job, uint32_t ram_bytes, bool graphics_v2)
{
    if (!channel_fields_valid(job)) {
        return false;
    }
    if (!list_channel_active(job)) {
        return inactive_valid(job);
    }
    uint32_t flags = pair_flags(job->phase);
    if ((job->flags & 15) != flags ||
        (!(flags & LIST_WORD0) && job->pair[0]) ||
        (!(flags & LIST_WORD1) && job->pair[1]) ||
        (!(flags & LIST_ADJACENT0) && job->adjacent[0]) ||
        (!(flags & LIST_ADJACENT1) && job->adjacent[1])) {
        return false;
    }
    if (job->system_kind == LIST_SYSTEM_NONE) {
        if (!ordinary_active_valid(job, ram_bytes, graphics_v2)) {
            return false;
        }
        if ((flags & LIST_WORD1) && !list_pair_valid(job, job->pair, job->pc)) {
            return false;
        }
        if ((flags & LIST_ADJACENT1) && !list_pair_valid(job, job->adjacent, job->pc + 1)) {
            return false;
        }
    }
    return true;
}

static bool request_matches(const ListRequest *saved, const ListRequest *made)
{
    return saved->command == made->command && saved->address == made->address &&
           saved->data == made->data && saved->lanes == made->lanes &&
           saved->phase == made->phase && saved->generation == made->generation;
}

static bool latch_valid(const Cpu *cpu, uint32_t ram_bytes, bool graphics_v2)
{
    const ListRequest *request = &cpu->list_bus.request;
    if (request->command == CONS32_BUS_IDLE) {
        return true;
    }
    if (request->channel >= LIST_CHANNEL_COUNT ||
        (cpu->list_bus.waited != 0 &&
         request->address >= ram_bytes && request->address < CONS32_GFX_BASE)) {
        return false;
    }
    if (request->phase == LIST_PHASE_PCM_READ) {
        const ListChannel *job = &cpu->list.channels[request->channel];
        if (cpu->list.stream_channel != request->channel + 1 || !job->pcm_slot_reserved ||
            job->pcm_head == job->pcm_tail || !pcm_job_valid(job)) {
            return false;
        }
        ListRequest made = {
            .command = CONS32_BUS_READ, .lanes = 15, .phase = job->phase,
            .generation = job->generation,
            .address = job->pcm_address + 4 * (job->pcm_head & (job->pcm_capacity - 1)),
        };
        return request_matches(request, &made);
    }
    ListRequest made;
    return list_request_for(&cpu->list, request->channel, &made, graphics_v2) &&
           request_matches(request, &made);
}

static bool channels_valid(const Cpu *cpu, uint32_t ram_bytes, bool graphics_v2)
{
    const ListEngine *engine = &cpu->list;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *job = &engine->channels[i];
        const ListRequest *request = &cpu->list_bus.request;
        if (!channel_valid(job, ram_bytes, graphics_v2) ||
            ((job->phase == LIST_PHASE_TIMED_MOVE) != (engine->timed_channel == i + 1)) ||
            ((job->phase == LIST_PHASE_PCM_READ) != (engine->stream_channel == i + 1)) ||
            (job->pcm_slot_reserved != (request->phase == LIST_PHASE_PCM_READ &&
                                        request->channel == i))) {
            return false;
        }
        if (!list_channel_active(job)) {
            continue;
        }
        for (uint32_t j = 0; j < i; j++) {
            const ListChannel *other = &engine->channels[j];
            if (list_channel_active(other) && list_config_conflicts(&job->config, &other->config)) {
                return false;
            }
        }
    }
    return latch_valid(cpu, ram_bytes, graphics_v2);
}

/* Without the devices the selection is unknown, so this pre-check applies the V1 rules, which
 * accept every V2 endpoint. snapshot_list_devices_valid then applies the machine's selection. */
bool snapshot_list_cpu_valid(const Cpu *cpu)
{
    return channels_valid(cpu, CONS32_RAM_MAX_BYTES, false) &&
           snapshot_list_timing_valid(cpu, false);
}

static bool pcm_devices_valid(const ListEngine *engine, const uint8_t *devices)
{
    uint32_t owner = engine->stream_channel;
    if (!sound_pcm_state_valid(devices, owner != 0)) {
        return false;
    }
    if (owner == 0) {
        return true;
    }
    const ListChannel *job = &engine->channels[owner - 1];
    uint32_t occupancy = sound_pcm_occupancy(devices);
    if (job->pcm_slot_reserved && occupancy == SOUND_PCM_WORDS) {
        return false;
    }
    if (job->state == LIST_STREAM_BOUND) {
        return !(job->pcm_head || job->pcm_tail || job->pcm_slot_reserved || occupancy);
    }
    if (job->state == LIST_DRAINING) {
        return (job->flags & LIST_PCM_SEALED) && job->pcm_head == job->pcm_final &&
               !job->pcm_slot_reserved && occupancy != 0;
    }
    return true;
}

bool snapshot_list_devices_valid(const Cpu *cpu, const uint8_t *devices, uint32_t ram_bytes)
{
    const ListEngine *engine = &cpu->list;
    bool graphics_v2 = graphics_is_v2(devices);
    return channels_valid(cpu, ram_bytes, graphics_v2) &&
           snapshot_list_timing_valid(cpu, graphics_v2) &&
           snapshot_list_timing_devices_valid(cpu, devices) && pcm_devices_valid(engine, devices) &&
           list_video_state_valid(engine, devices) && list_disk_state_valid(engine, devices, ram_bytes) &&
           list_console_state_valid(engine, devices, ram_bytes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
