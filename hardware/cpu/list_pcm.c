/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_pcm.h"

#include "../devices/sound_pcm.h"
#include "list_internal.h"

ListPcmView list_pcm_view(const ListEngine *engine, const uint8_t *devices)
{
    uint32_t owner = engine->stream_channel;
    return (ListPcmView){
        .owner = owner,
        .tail = owner == 0 ? 0 : engine->channels[owner - 1].pcm_tail,
        .occupancy = sound_pcm_occupancy(devices),
    };
}

static uint32_t pcm_address(const ListChannel *channel)
{
    return channel->pcm_address + 4 * (channel->pcm_head & (channel->pcm_capacity - 1));
}

bool list_pcm_request(const ListEngine *engine, const ListPcmView *before, const uint8_t *devices,
                      uint32_t index, ListRequest *request)
{
    if (engine->stream_channel != index + 1 || before->owner != index + 1) {
        return false;
    }
    const ListChannel *channel = &engine->channels[index];
    if (channel->phase != LIST_PHASE_PCM_READ || channel->pcm_head == before->tail ||
        channel->pcm_slot_reserved || sound_pcm_occupancy(devices) == SOUND_PCM_WORDS) {
        return false;
    }
    *request = (ListRequest){
        .channel = index, .generation = channel->generation, .phase = LIST_PHASE_PCM_READ,
        .priority = before->occupancy < 64 ? LIST_CRITICAL :
                    before->occupancy < 128 ? LIST_URGENT : LIST_NORMAL,
        .command = CONS32_BUS_READ, .address = pcm_address(channel), .lanes = 15,
    };
    return true;
}

void list_pcm_complete(ListEngine *engine, uint8_t *devices, const ListRequest *request,
                       uint64_t reply)
{
    uint32_t index = request->channel;
    if (engine->stream_channel != index + 1) {
        return;
    }
    ListChannel *channel = &engine->channels[index];
    if (channel->generation != request->generation || !channel->pcm_slot_reserved ||
        channel->phase != LIST_PHASE_PCM_READ) {
        return;
    }
    channel->pcm_slot_reserved = 0;
    if ((reply & (CONS32_BUS_ERROR | CONS32_BUS_REFUSED)) != 0 ||
        request->address != pcm_address(channel) || !sound_pcm_push(devices, (uint32_t)reply)) {
        list_terminal(engine, index, LIST_ERROR, LIST_ENDPOINT, request->address);
        return;
    }
    uint32_t queued = channel->pcm_tail - channel->pcm_head;
    channel->pcm_head++;
    channel->pcm_previous_occupancy = queued - 1;
    if (queued == channel->pcm_capacity / 2) {
        channel->events |= LIST_EVENT_HALF;
    }
}

static uint32_t mix_stream(ListEngine *engine, uint8_t *devices, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    uint32_t count = sound_pcm_occupancy(devices);
    bool fetched_end = (channel->flags & LIST_PCM_SEALED) &&
                       channel->pcm_head == channel->pcm_final;
    if (channel->state == LIST_PRIMING) {
        if (count < 64 && !fetched_end) {
            return 0;
        }
        channel->state = LIST_PLAYING;
        channel->events |= LIST_EVENT_STARTED;
    }
    if (fetched_end) {
        channel->state = LIST_DRAINING;
    }
    if (count == 0) {
        sound_pcm_miss(devices);
        channel->events |= LIST_EVENT_UNDERRUN;
        return 0;
    }
    uint32_t packed = sound_pcm_pop(devices);
    if (fetched_end && count == 1) {
        list_terminal(engine, index, LIST_DONE, 0, 0);
    }
    return packed;
}

uint32_t list_pcm_mix(ListEngine *engine, uint8_t *devices, uint32_t prior_owner)
{
    uint32_t owner = engine->stream_channel;
    if (owner != prior_owner) {
        sound_pcm_clear(devices);
        return 0;
    }
    if (owner == 0) {
        return 0;
    }
    ListChannel *channel = &engine->channels[owner - 1];
    if (channel->state == LIST_STREAM_BOUND) {
        channel->state = LIST_PRIMING;
    }
    if ((channel->flags & LIST_PCM_SEALED) && channel->pcm_head == channel->pcm_final &&
        sound_pcm_occupancy(devices) == 0) {
        list_terminal(engine, owner - 1, LIST_DONE, 0, 0);
        return 0;
    }
    return sound_pcm_due(devices) ? mix_stream(engine, devices, owner - 1) : 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
