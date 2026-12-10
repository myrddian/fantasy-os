/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_internal.h"

#include "../devices/sound_internal.h"

enum {
    TIMED_SERVICE_EDGES = 12,
    TIMED_SPACING = 16,
};

static bool forward(uint64_t distance)
{
    return distance != 0 && distance <= UINT64_MAX / 2;
}

static uint64_t eligible_delay(const ListChannel *channel, const ListDeviceView *now)
{
    uint32_t current = channel->wait_mode == 5 ? (uint32_t)now->clocks : now->sample;
    uint32_t distance = channel->wait_operand - current;
    if (distance == 0 || distance > UINT32_MAX / 2) {
        return 0;
    }
    if (channel->wait_mode == 5) {
        return distance;
    }
    /* The target sample is the first edge at or beyond distance accumulator wraps. */
    uint64_t increments = (uint64_t)distance * SOUND_CLOCK_RATE - now->sound_phase;
    uint64_t sample_delay = (increments + CONS32_SAMPLE_RATE - 1) / CONS32_SAMPLE_RATE;
    return sample_delay > TIMED_SERVICE_EDGES ? sample_delay - TIMED_SERVICE_EDGES : 0;
}

static bool timing_overlaps(const ListEngine *engine, uint64_t edge)
{
    if (engine->timed_channel != 0) {
        return true;
    }
    if (!engine->cooldown_valid) {
        return false;
    }
    uint64_t distance = edge - engine->last_timed_edge;
    return !forward(distance) || distance < TIMED_SPACING;
}

void list_timing_arm(ListEngine *engine, uint32_t index, const ListDeviceView *now)
{
    ListChannel *channel = &engine->channels[index];
    uint32_t address = list_move_address(channel->adjacent[0]);
    if (!list_move_valid(&channel->config, address, engine->graphics_v2)) {
        list_terminal(engine, index, LIST_ERROR, LIST_RANGE, address);
        return;
    }
    /* The standard sound voice window gives each voice 16 aligned register offsets. */
    uint32_t reg = (address & 0x3fu) / 4;
    if (!sound_voice_value_valid(reg, channel->adjacent[1])) {
        list_terminal(engine, index, LIST_ERROR, LIST_ENDPOINT, address);
        return;
    }
    uint64_t delay = eligible_delay(channel, now);
    if (!forward(delay)) {
        list_terminal(engine, index, LIST_ERROR, LIST_LATE, 0);
        return;
    }
    uint64_t edge = now->clocks + delay;
    if (timing_overlaps(engine, edge)) {
        list_terminal(engine, index, LIST_ERROR, LIST_OVERLAP, 0);
        return;
    }
    engine->timed_channel = index + 1;
    engine->timed_generation = channel->generation;
    engine->timed_edge = edge;
    engine->last_timed_edge = edge;
    engine->cooldown_valid = true;
    channel->phase = LIST_PHASE_TIMED_MOVE;
    channel->state = LIST_ARMED;
}

void list_timing_tick(ListEngine *engine, uint64_t now)
{
    if (engine->timed_channel != 0) {
        uint64_t age = now - engine->timed_edge;
        /* The last allowed reply is already observed before this edge's device tick. */
        if (forward(age) && age >= TIMED_SERVICE_EDGES - 1) {
            list_terminal(engine, engine->timed_channel - 1, LIST_ERROR, LIST_LATE, 0);
        }
    }
    if (engine->cooldown_valid) {
        uint64_t age = now - engine->last_timed_edge;
        if (forward(age) && age >= TIMED_SPACING) {
            engine->cooldown_valid = false;
            engine->last_timed_edge = 0;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
