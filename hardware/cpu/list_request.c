/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_internal.h"
#include "list_sample.h"
#include "list_system_console.h"
#include "list_system_disk.h"

static uint32_t descriptor_address(const ListChannel *channel)
{
    uint32_t index = list_argument(channel->pair[0]);
    return channel->config.desc_base + LIST_DESCRIPTOR_BYTES * index + 4 * channel->desc_read;
}

static uint32_t copy_address(const ListChannel *channel, bool write)
{
    bool device_source = channel->desc[3] != 0;
    uint32_t base = channel->desc[write != device_source ? 1 : 0];
    return base + 4 * channel->progress;
}

static bool command_request(const ListChannel *channel, ListRequest *request, bool graphics_v2)
{
    uint32_t phase = request->phase;
    uint32_t base = channel->config.list_base;
    switch (phase) {
    case LIST_PHASE_PAIR0:
    case LIST_PHASE_PAIR1:
        if (channel->pc >= channel->config.list_count) {
            return false;
        }
        request->address = base + 8 * channel->pc + 4 * (phase == LIST_PHASE_PAIR1);
        return true;
    case LIST_PHASE_ADJACENT0:
    case LIST_PHASE_ADJACENT1:
        if (channel->pc + 1 >= channel->config.list_count ||
            (channel->flags & LIST_ADJACENT1)) {
            return false;
        }
        request->address = base + 8 * (channel->pc + 1) + 4 * (phase == LIST_PHASE_ADJACENT1);
        return true;
    case LIST_PHASE_DECODE:
        request->address = list_move_address(channel->pair[0]);
        if (list_opcode(channel->pair[0]) != LIST_MOVE ||
            !list_move_valid(&channel->config, request->address, graphics_v2)) {
            return false;
        }
        request->command = CONS32_BUS_WRITE;
        request->data = channel->pair[1];
        request->priority = (channel->flags & LIST_WAIT_URGENT) ? LIST_URGENT : LIST_NORMAL;
        return true;
    default:
        return false;
    }
}

static bool copy_descriptor_valid(const ListChannel *channel, bool graphics_v2)
{
    switch (channel->system_kind) {
    case LIST_SYSTEM_DISK: return list_disk_descriptor_valid(channel);
    case LIST_SYSTEM_CONSOLE: return list_console_descriptor_valid(channel);
    default: return list_copy_valid(&channel->config, channel->desc, graphics_v2);
    }
}

static bool transfer_request(const ListChannel *channel, ListRequest *request, bool graphics_v2)
{
    uint32_t phase = request->phase;
    if (phase == LIST_PHASE_DESCRIPTOR) {
        if (channel->desc_read >= 4 ||
            list_argument(channel->pair[0]) >= channel->config.desc_count) {
            return false;
        }
        request->address = descriptor_address(channel);
        return true;
    }
    bool copy = phase == LIST_PHASE_COPY_READ || phase == LIST_PHASE_COPY_WRITE;
    if (copy && channel->progress < channel->desc[2] && copy_descriptor_valid(channel, graphics_v2)) {
        bool write = phase == LIST_PHASE_COPY_WRITE;
        request->address = copy_address(channel, write);
        request->command = write ? CONS32_BUS_WRITE : CONS32_BUS_READ;
        request->data = write ? channel->copy_word : 0;
        return true;
    }
    return false;
}

static bool timed_request(const ListEngine *engine, const ListChannel *channel, ListRequest *request,
                          bool graphics_v2)
{
    if (request->phase != LIST_PHASE_TIMED_MOVE || engine->timed_channel != request->channel + 1 ||
        engine->timed_generation != request->generation ||
        !(channel->config.authority & LIST_SOUND) || list_opcode(channel->adjacent[0]) != LIST_MOVE) {
        return false;
    }
    uint32_t address = list_move_address(channel->adjacent[0]);
    if (!list_move_valid(&channel->config, address, graphics_v2)) {
        return false;
    }
    request->priority = LIST_TIMED;
    request->command = CONS32_BUS_WRITE;
    request->address = address;
    request->data = channel->adjacent[1];
    return true;
}

bool list_request_for(const ListEngine *engine, uint32_t index, ListRequest *request,
                      bool graphics_v2)
{
    if (index >= LIST_CHANNEL_COUNT || !list_channel_active(&engine->channels[index])) {
        return false;
    }
    const ListChannel *channel = &engine->channels[index];
    ListRequest candidate = {
        .channel = index, .generation = channel->generation, .phase = channel->phase,
        .command = CONS32_BUS_READ, .lanes = 15,
    };
    if (!command_request(channel, &candidate, graphics_v2) &&
        !transfer_request(channel, &candidate, graphics_v2) &&
        !list_sample_request(channel, &candidate) &&
        !timed_request(engine, channel, &candidate, graphics_v2)) {
        return false;
    }
    *request = candidate;
    return true;
}

bool list_request(const ListEngine *engine, uint32_t index, ListRequest *request)
{
    return list_request_for(engine, index, request, engine->graphics_v2);
}

static void bind_stream(ListEngine *engine, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    const uint32_t *desc = channel->desc;
    uint32_t capacity = desc[1];
    if (desc[3] != 0 || capacity < 64 || capacity > LIST_MAX_PCM_WORDS ||
        (capacity & (capacity - 1)) != 0 || desc[2] > capacity) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        return;
    }
    if (!(channel->config.authority & LIST_SOUND) || (desc[0] & 3u) ||
        !list_range(channel->config.data_base, channel->config.data_bytes, desc[0], 4 * capacity)) {
        list_terminal(engine, index, LIST_ERROR, LIST_RANGE, desc[0]);
        return;
    }
    if (engine->stream_channel != 0) {
        list_terminal(engine, index, LIST_ERROR, LIST_BUSY, 0);
        return;
    }
    channel->pcm_address = desc[0];
    channel->pcm_capacity = capacity;
    channel->pcm_final = desc[2];
    channel->state = LIST_STREAM_BOUND;
    channel->phase = LIST_PHASE_PCM_READ;
    channel->events |= LIST_EVENT_BOUND;
    engine->stream_channel = index + 1;
}

static void descriptor_complete(ListEngine *engine, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    if (list_opcode(channel->pair[0]) == LIST_STREAM) {
        bind_stream(engine, index);
    } else if (channel->desc[2] == 0 || channel->desc[2] > LIST_MAX_COPY_WORDS ||
               channel->desc[3] > 1) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
    } else if (!list_copy_valid(&channel->config, channel->desc, engine->graphics_v2)) {
        list_terminal(engine, index, LIST_ERROR, LIST_RANGE, channel->desc[1]);
    } else {
        channel->phase = LIST_PHASE_COPY_READ;
    }
}

static bool matching_request(const ListEngine *engine, const ListRequest *request)
{
    ListRequest current;
    return list_request(engine, request->channel, &current) &&
           request->generation == current.generation && request->phase == current.phase &&
           request->command == current.command && request->address == current.address &&
           request->lanes == current.lanes && request->data == current.data;
}

static void complete_pair(ListChannel *channel, uint32_t phase, uint32_t value)
{
    switch (phase) {
    case LIST_PHASE_PAIR0:
        channel->pair[0] = value;
        channel->flags |= LIST_WORD0;
        channel->state = LIST_RUNNING;
        channel->phase = LIST_PHASE_PAIR1;
        break;
    case LIST_PHASE_PAIR1:
        channel->pair[1] = value;
        channel->flags |= LIST_WORD1;
        channel->phase = LIST_PHASE_DECODE;
        break;
    case LIST_PHASE_ADJACENT0:
        channel->adjacent[0] = value;
        channel->flags |= LIST_ADJACENT0;
        channel->phase = LIST_PHASE_ADJACENT1;
        break;
    case LIST_PHASE_ADJACENT1:
        channel->adjacent[1] = value;
        channel->flags |= LIST_ADJACENT1;
        break;
    default:
        break;
    }
}

void list_complete(ListEngine *engine, const ListRequest *request, uint64_t reply)
{
    if (!(reply & CONS32_BUS_READY) || !matching_request(engine, request)) {
        return;
    }
    uint32_t index = request->channel;
    if (reply & (CONS32_BUS_ERROR | CONS32_BUS_REFUSED)) {
        list_terminal(engine, index, LIST_ERROR, LIST_ENDPOINT, request->address);
        return;
    }
    ListChannel *channel = &engine->channels[index];
    switch (request->phase) {
    case LIST_PHASE_SAMPLE_READ:
        list_sample_complete(engine, index, (uint32_t)reply);
        break;
    case LIST_PHASE_DESCRIPTOR:
        channel->desc[channel->desc_read++] = (uint32_t)reply;
        if (channel->desc_read == 4) {
            descriptor_complete(engine, index);
        }
        break;
    case LIST_PHASE_COPY_READ:
        channel->copy_word = (uint32_t)reply;
        channel->phase = LIST_PHASE_COPY_WRITE;
        break;
    case LIST_PHASE_COPY_WRITE:
        channel->copy_word = 0;
        channel->progress++;
        if (channel->progress == channel->desc[2]) {
            if (channel->system_kind != LIST_SYSTEM_NONE) {
                list_terminal(engine, index, LIST_DONE, 0, 0);
            } else {
                list_next(channel, channel->pc + 1);
            }
        } else {
            channel->phase = LIST_PHASE_COPY_READ;
        }
        break;
    case LIST_PHASE_DECODE:
        list_next(channel, channel->pc + 1);
        break;
    case LIST_PHASE_TIMED_MOVE:
        engine->timed_channel = 0;
        engine->timed_generation = 0;
        engine->timed_edge = 0;
        list_next(channel, channel->pc + 2);
        break;
    default:
        complete_pair(channel, request->phase, (uint32_t)reply);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
