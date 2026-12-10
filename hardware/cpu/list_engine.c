/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_internal.h"
#include "list_sample.h"

bool list_irq_pending(const ListEngine *engine)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        if (engine->channels[i].events != 0) {
            return true;
        }
    }
    return false;
}

bool list_active(const ListEngine *engine)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        if (list_channel_active(&engine->channels[i])) {
            return true;
        }
    }
    return false;
}

void list_next(ListChannel *channel, uint32_t pc)
{
    channel->pc = pc;
    channel->state = LIST_RUNNING;
    channel->phase = LIST_PHASE_PAIR0;
    channel->pair[0] = 0;
    channel->pair[1] = 0;
    channel->adjacent[0] = 0;
    channel->adjacent[1] = 0;
    channel->flags &= LIST_PCM_SEALED;
    channel->draw_surface = 0;
    channel->desc_read = 0;
    for (uint32_t i = 0; i < 4; i++) {
        channel->desc[i] = 0;
    }
    channel->wait_mode = 0;
    channel->wait_operand = 0;
}

void list_terminal(ListEngine *engine, uint32_t index, uint32_t state, uint32_t error,
                   uint32_t address)
{
    ListChannel *channel = &engine->channels[index];
    uint32_t event = LIST_EVENT_DONE;
    if (state == LIST_CANCELLED) {
        event = LIST_EVENT_CANCELLED;
    } else if (state == LIST_ERROR) {
        event = LIST_EVENT_ERROR;
    }
    if (engine->stream_channel == index + 1) {
        engine->stream_channel = 0;
    }
    if (engine->timed_channel == index + 1) {
        engine->timed_channel = 0;
        engine->timed_generation = 0;
        engine->timed_edge = 0;
    }
    *channel = (ListChannel){
        .config = channel->config, .generation = channel->generation, .state = state,
        .error = error, .error_address = address, .events = channel->events | event,
        .pc = channel->pc, .progress = channel->progress, .system_kind = channel->system_kind,
    };
    if (channel->system_kind != LIST_SYSTEM_NONE) {
        channel->pc = state == LIST_DONE ? 1 : 0;
        channel->pair[0] = state == LIST_DONE ? 0 : UINT32_C(0x30000000);
        channel->flags = LIST_WORD0 | LIST_WORD1;
    }
}

static bool wait_valid(uint32_t mode, uint32_t operand)
{
    return mode == 0 || mode == 1 || mode == 5 || mode == 6 ||
           ((mode == 2 || mode == 3) && operand == 0) || (mode == 4 && operand <= 256);
}

bool list_pair_valid(const ListChannel *channel, const uint32_t *words, uint32_t pc)
{
    uint32_t op = list_opcode(words[0]);
    uint32_t arg = list_argument(words[0]);
    uint32_t operand = words[1];
    switch (op) {
    case LIST_END: return arg == 0 && operand == 0;
    case LIST_MOVE: return (arg & 3u) == 0;
    case LIST_WAIT: return wait_valid(arg, operand) && pc + 1 < channel->config.list_count;
    case LIST_COPY:
    case LIST_STREAM: return arg < channel->config.desc_count && operand == 0;
    case LIST_SIGNAL: return arg < 16 && operand == 0;
    case LIST_LOOP: return arg != 0 && arg <= UINT16_MAX && operand < pc;
    case LIST_JUMP: return arg == 0 && operand < channel->config.list_count;
    case LIST_PUBLISH: return arg == 0;
    case LIST_SAMPLE_BATCH: return list_sample_header_valid(channel, words, pc);
    default: return false;
    }
}

static void decode_loop(ListEngine *engine, uint32_t index, uint32_t count, uint32_t operand)
{
    ListChannel *channel = &engine->channels[index];
    if (channel->loop_remaining != 0 && channel->loop_pc != channel->pc) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        return;
    }
    if (channel->loop_remaining != 0) {
        channel->loop_remaining--;
    } else {
        channel->loop_pc = channel->pc;
        channel->loop_remaining = count - 1;
    }
    if (channel->loop_remaining == 0) {
        channel->loop_pc = 0;
        list_next(channel, channel->pc + 1);
    } else {
        list_next(channel, operand);
    }
}

static void decode_descriptor(ListChannel *channel, uint32_t op)
{
    channel->desc_read = 0;
    for (uint32_t i = 0; i < 4; i++) {
        channel->desc[i] = 0;
    }
    channel->phase = LIST_PHASE_DESCRIPTOR;
    if (op == LIST_COPY) {
        channel->progress = 0;
    }
}

static void decode(ListEngine *engine, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    uint32_t op = list_opcode(channel->pair[0]);
    uint32_t arg = list_argument(channel->pair[0]);
    uint32_t operand = channel->pair[1];
    bool sample = (channel->config.authority & LIST_SAMPLE_MASK) != 0;
    if (!list_pair_valid(channel, channel->pair, channel->pc) || op == LIST_SAMPLE_BATCH ||
        (sample && op != LIST_END && (op != LIST_WAIT || arg < 5))) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        return;
    }
    switch (op) {
    case LIST_END:
        list_terminal(engine, index, LIST_DONE, 0, 0);
        break;
    case LIST_MOVE:
        if (!list_move_valid(&channel->config, list_move_address(channel->pair[0]),
                             engine->graphics_v2)) {
            list_terminal(engine, index, LIST_ERROR, LIST_RANGE,
                          list_move_address(channel->pair[0]));
        }
        break;
    case LIST_WAIT:
        channel->wait_mode = arg;
        channel->wait_operand = operand;
        channel->state = LIST_WAITING;
        channel->phase = LIST_PHASE_ADJACENT0;
        break;
    case LIST_COPY:
    case LIST_STREAM:
        decode_descriptor(channel, op);
        break;
    case LIST_SIGNAL:
        channel->events |= 1u << arg;
        list_next(channel, channel->pc + 1);
        break;
    case LIST_LOOP:
        decode_loop(engine, index, arg, operand);
        break;
    case LIST_JUMP:
        if (channel->loop_remaining != 0) {
            list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        } else {
            list_next(channel, operand);
        }
        break;
    case LIST_PUBLISH:
        if (channel->config.authority & LIST_GRAPHICS) {
            channel->phase = LIST_PHASE_PUBLISH;
        } else {
            list_terminal(engine, index, LIST_ERROR, LIST_RANGE, LIST_STAGE_BASE);
        }
        break;
    default:
        break;
    }
}

static bool arm_wait(ListEngine *engine, uint32_t index)
{
    ListChannel *channel = &engine->channels[index];
    if (!list_pair_valid(channel, channel->adjacent, channel->pc + 1)) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        return false;
    }
    uint32_t op = list_opcode(channel->adjacent[0]);
    if (channel->config.authority & LIST_SAMPLE_MASK) {
        if (channel->wait_mode < 5 || op != LIST_SAMPLE_BATCH) {
            list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        } else {
            list_sample_prepare(channel);
        }
        return false;
    }
    if (channel->wait_mode >= 5 && (op != LIST_MOVE || !(channel->config.authority & LIST_SOUND))) {
        list_terminal(engine, index, LIST_ERROR, LIST_INVALID, 0);
        return false;
    }
    channel->phase = LIST_PHASE_WAIT;
    channel->state = channel->wait_mode < 5 && op == LIST_SIGNAL ? LIST_ARMED : LIST_WAITING;
    return true;
}

uint32_t list_step(ListEngine *engine)
{
    uint32_t armed = 0;
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        ListChannel *channel = &engine->channels[i];
        if (channel->phase == LIST_PHASE_PAIR0 && channel->pc >= channel->config.list_count) {
            list_terminal(engine, i, LIST_ERROR, LIST_INVALID, 0);
        } else if (channel->phase == LIST_PHASE_DECODE) {
            decode(engine, i);
        } else if (channel->phase == LIST_PHASE_ADJACENT1 && (channel->flags & LIST_ADJACENT1)) {
            if (arm_wait(engine, i)) {
                armed |= 1u << i;
            }
        }
    }
    return armed;
}

static void release_wait(ListChannel *channel)
{
    uint32_t first = channel->adjacent[0];
    uint32_t second = channel->adjacent[1];
    if (list_opcode(first) == LIST_SIGNAL) {
        channel->events |= 1u << list_argument(first);
        list_next(channel, channel->pc + 2);
    } else {
        list_next(channel, channel->pc + 1);
        channel->pair[0] = first;
        channel->pair[1] = second;
        channel->flags |= LIST_WORD0 | LIST_WORD1;
        if (list_opcode(first) == LIST_MOVE) {
            channel->flags |= LIST_WAIT_URGENT;
        }
        channel->phase = LIST_PHASE_DECODE;
    }
}

static uint32_t absolute_distance(const ListChannel *channel, const ListDeviceView *view)
{
    uint32_t count = channel->wait_mode == 0 ? (uint32_t)view->clocks : view->sample;
    return channel->wait_operand - count;
}

static bool level_met(const ListChannel *channel, const ListDeviceView *view)
{
    return (channel->wait_mode == 3 && view->blitter_idle) ||
           (channel->wait_mode == 4 && view->pcm_bound && view->fifo_words >= channel->wait_operand);
}

static void observe_wait(ListEngine *engine, uint32_t index, const ListDeviceView *at_arm,
                         const ListDeviceView *after_tick, bool just_armed)
{
    ListChannel *channel = &engine->channels[index];
    if (channel->wait_mode >= 5) {
        if (just_armed) {
            list_timing_arm(engine, index, after_tick);
        }
        return;
    }
    if (channel->wait_mode <= 1) {
        uint32_t distance = absolute_distance(channel, after_tick);
        uint32_t prior = just_armed ? absolute_distance(channel, at_arm) : 1;
        uint32_t last_future = UINT32_C(0x7fffffff);
        if (prior == 0 || prior > last_future || distance > last_future) {
            list_terminal(engine, index, LIST_ERROR, LIST_LATE, 0);
        } else if (distance == 0) {
            release_wait(channel);
        }
        return;
    }
    if ((channel->wait_mode == 2 && after_tick->vblank) ||
        (level_met(channel, after_tick) && (!just_armed || !level_met(channel, at_arm)))) {
        release_wait(channel);
    }
}

void list_events(ListEngine *engine, const ListDeviceView *at_arm, const ListDeviceView *after_tick,
                 uint32_t armed_this_edge)
{
    list_timing_tick(engine, after_tick->clocks);
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        if (engine->channels[i].phase == LIST_PHASE_WAIT) {
            observe_wait(engine, i, at_arm, after_tick, (armed_this_edge & (1u << i)) != 0);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
