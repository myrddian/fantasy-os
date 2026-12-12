/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_internal.h"
#include "list_system_console.h"
#include "list_system_disk.h"

#include "../devices/internal.h"

enum { CHANNEL_BASE = 0x100, CHANNEL_STRIDE = 0x80, CHANNEL_LAST = 0x50 };

static bool channel_address(uint32_t offset, uint32_t *index, uint32_t *reg)
{
    if (offset < CHANNEL_BASE || offset >= CHANNEL_BASE + LIST_CHANNEL_COUNT * CHANNEL_STRIDE) {
        return false;
    }
    offset -= CHANNEL_BASE;
    *index = offset / CHANNEL_STRIDE;
    *reg = offset % CHANNEL_STRIDE;
    return *reg <= CHANNEL_LAST;
}

static uint32_t config_get(const ListConfig *config, uint32_t reg)
{
    switch (reg) {
    case 0x00: return config->list_base;
    case 0x04: return config->list_count;
    case 0x08: return config->desc_base;
    case 0x0c: return config->desc_count;
    case 0x10: return config->data_base;
    case 0x14: return config->data_bytes;
    case 0x18: return config->authority;
    case 0x1c: return config->graphics_base;
    default: return config->graphics_bytes;
    }
}

static void config_set(ListConfig *config, uint32_t reg, uint32_t data)
{
    switch (reg) {
    case 0x00: config->list_base = data; break;
    case 0x04: config->list_count = data; break;
    case 0x08: config->desc_base = data; break;
    case 0x0c: config->desc_count = data; break;
    case 0x10: config->data_base = data; break;
    case 0x14: config->data_bytes = data; break;
    case 0x18: config->authority = data; break;
    case 0x1c: config->graphics_base = data; break;
    default: config->graphics_bytes = data; break;
    }
}

static bool channel_peek(const ListChannel *channel, uint32_t reg, uint32_t *out)
{
    if (reg <= 0x20) {
        *out = config_get(&channel->config, reg);
        return true;
    }
    switch (reg) {
    case 0x28: *out = channel->state | (channel->error << 8); return true;
    case 0x2c: *out = channel->generation; return true;
    case 0x30: *out = channel->events; return true;
    case 0x38: *out = channel->pc; return true;
    case 0x3c: *out = channel->progress; return true;
    case 0x40: *out = channel->error_address; return true;
    case 0x44: *out = channel->pcm_head; return true;
    case 0x48: *out = channel->pcm_tail; return true;
    case 0x4c: *out = channel->pcm_capacity; return true;
    case 0x50: *out = channel->config.system_target; return true;
    default: return false;
    }
}

static bool common_peek(const ListEngine *engine, const ListDeviceView *view, uint32_t offset,
                        uint32_t *out)
{
    switch (offset) {
    case 0: *out = 1; return true;
    case 4: *out = view->sample; return true;
    case 8:
        *out = 0;
        for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
            *out |= (uint32_t)(engine->channels[i].events != 0) << i;
        }
        return true;
    case 0x0c: *out = view->fifo_words; return true;
    case 0x10: *out = view->frame; return true;
    case 0x14: *out = view->underruns; return true;
    case 0x18: /* System sector and console copy, timed sample batches, and under contract 9 the V2 bus. */
        *out = view->contract_9 ? 15 : 7;
        return true;
    default: return false;
    }
}

bool list_control_peek(const ListEngine *engine, const ListDeviceView *view, uint32_t address,
                       uint32_t *out)
{
    if ((address & 3u) || !list_range(LIST_CONTROL_BASE, LIST_CONTROL_SIZE, address, 4)) {
        return false;
    }
    uint32_t offset = address - LIST_CONTROL_BASE;
    uint32_t index, reg;
    if (channel_address(offset, &index, &reg)) {
        return channel_peek(&engine->channels[index], reg, out);
    }
    return common_peek(engine, view, offset, out);
}

static bool channel_conflict(const ListEngine *engine, uint32_t index)
{
    const ListChannel *channel = &engine->channels[index];
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *other = &engine->channels[i];
        if (i != index && list_channel_active(other) &&
            list_config_conflicts(&channel->config, &other->config)) {
            return true;
        }
    }
    return false;
}

static bool pcm_open(const ListChannel *channel)
{
    return (channel->state == LIST_STREAM_BOUND || channel->state == LIST_PRIMING ||
            channel->state == LIST_PLAYING) && !(channel->flags & LIST_PCM_SEALED);
}

static uint64_t pcm_publish(ListChannel *channel, uint32_t data)
{
    if (!pcm_open(channel)) {
        return BUS_REFUSAL(VALUE);
    }
    uint32_t queued = channel->pcm_tail - channel->pcm_head;
    if (data - channel->pcm_tail > channel->pcm_capacity - queued ||
        (channel->pcm_final != 0 && data > channel->pcm_final)) {
        return BUS_REFUSAL(VALUE);
    }
    channel->pcm_tail = data;
    channel->pcm_previous_occupancy = data - channel->pcm_head;
    if (channel->pcm_tail == channel->pcm_final && channel->pcm_final != 0) {
        channel->flags |= LIST_PCM_SEALED;
    }
    return CONS32_BUS_READY;
}

static uint64_t start(ListEngine *engine, uint32_t index, uint32_t ram_bytes)
{
    ListChannel *channel = &engine->channels[index];
    if (list_channel_active(channel)) {
        return BUS_REFUSAL(BUSY);
    }
    if (!list_config_valid(&channel->config, ram_bytes, engine->graphics_v2)) {
        return BUS_REFUSAL(VALUE);
    }
    if (channel_conflict(engine, index)) {
        return BUS_REFUSAL(BUSY);
    }
    uint32_t generation = channel->generation + 1;
    *channel = (ListChannel){
        .config = channel->config, .generation = generation ? generation : 1,
        .state = LIST_ACCEPTED, .phase = LIST_PHASE_PAIR0,
    };
    return CONS32_BUS_READY;
}

static uint64_t control_command(ListEngine *engine, uint8_t *devices, uint32_t index, uint32_t data,
                                uint32_t ram_bytes)
{
    ListChannel *channel = &engine->channels[index];
    switch (data) {
    case 1:
        return start(engine, index, ram_bytes);
    case 2:
        if (list_channel_active(channel)) {
            list_terminal(engine, index, LIST_CANCELLED, 0, 0);
        }
        return CONS32_BUS_READY;
    case 3:
        if (!pcm_open(channel) || channel->pcm_final != 0) {
            return BUS_REFUSAL(VALUE);
        }
        channel->pcm_final = channel->pcm_tail;
        channel->flags |= LIST_PCM_SEALED;
        return CONS32_BUS_READY;
    case 4:
        if (channel->config.authority == LIST_AUTHORITY_CONSOLE) {
            return list_console_start(engine, devices, index, ram_bytes);
        }
        return list_disk_start(engine, devices, index, ram_bytes);
    default:
        return BUS_REFUSAL(VALUE);
    }
}

static uint64_t channel_write(ListEngine *engine, uint8_t *devices, uint32_t index, uint32_t reg,
                              uint32_t data, uint32_t ram_bytes)
{
    ListChannel *channel = &engine->channels[index];
    if (reg <= 0x20) {
        if (list_channel_active(channel)) {
            return BUS_REFUSAL(BUSY);
        }
        config_set(&channel->config, reg, data);
        return CONS32_BUS_READY;
    }
    switch (reg) {
    case 0x24: return control_command(engine, devices, index, data, ram_bytes);
    case 0x34:
        channel->events &= ~(data & LIST_EVENT_MASK);
        return CONS32_BUS_READY;
    case 0x48: return pcm_publish(channel, data);
    case 0x50:
        if (list_channel_active(channel)) {
            return BUS_REFUSAL(BUSY);
        }
        channel->config.system_target = data;
        return CONS32_BUS_READY;
    default: return BUS_REFUSAL(DIRECTION);
    }
}

uint64_t list_control_access(ListEngine *engine, uint8_t *devices, const ListDeviceView *view,
                             uint32_t command, uint32_t address, uint32_t data, uint32_t lanes,
                             uint32_t profile)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }
    if ((command != CONS32_BUS_READ && command != CONS32_BUS_WRITE) || (address & 3u) ||
        lanes == 0 || lanes > 15 || !list_range(LIST_CONTROL_BASE, LIST_CONTROL_SIZE, address, 4)) {
        return BUS_FAILURE;
    }
    uint32_t offset = address - LIST_CONTROL_BASE;
    uint32_t index, reg, value;
    bool channel = channel_address(offset, &index, &reg);
    bool common = offset <= 0x18;
    bool stage = list_range(LIST_STAGE_BASE, 4 * LIST_STAGE_WORDS, address, 4);
    if (!channel && !common && !stage) {
        return BUS_FAILURE;
    }
    bool write = command == CONS32_BUS_WRITE;
    uint64_t reply;
    if (lanes != 15) {
        reply = BUS_REFUSAL(WIDTH);
    } else if (!write && list_control_peek(engine, view, address, &value)) {
        reply = CONS32_BUS_READY | value;
    } else if (write && channel) {
        reply = channel_write(engine, devices, index, reg, data, view->ram_bytes);
    } else {
        reply = BUS_REFUSAL(DIRECTION);
    }
    return device_bus_reply(reply, profile, write, lanes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
