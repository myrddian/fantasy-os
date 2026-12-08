/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot_list.h"

#include <stddef.h>

enum {
    LS_FLAGS, LS_CURSOR, LS_GRANTS, LS_TIMED, LS_TIMED_GENERATION, LS_EDGE, LS_LAST_EDGE,
    LS_COMMAND, LS_ADDRESS, LS_DATA, LS_LANES, LS_WAITED, LS_PHASE, LS_OWNER, LS_GENERATION,
    LS_STREAM, LS_CHANNELS,
    LS_CHANNEL_WORDS = 48,
    LS_SAMPLE = LS_CHANNELS + LIST_CHANNEL_COUNT * LS_CHANNEL_WORDS,
    LS_PARKED = 1,
    LS_COOLDOWN = 2,
};

_Static_assert(LS_SAMPLE + LIST_CHANNEL_COUNT * (LIST_SAMPLE_WORDS / 2) == SNAPSHOT_LIST_WORDS,
               "v7 list suffix layout");

/* Wire order is fixed independently of the private channel layout. */
#define CHANNEL_SLOT(field) offsetof(ListChannel, field)
static const size_t channel_slots[] = {
    CHANNEL_SLOT(config.list_base),
    CHANNEL_SLOT(config.list_count),
    CHANNEL_SLOT(config.desc_base),
    CHANNEL_SLOT(config.desc_count),
    CHANNEL_SLOT(config.data_base),
    CHANNEL_SLOT(config.data_bytes),
    CHANNEL_SLOT(config.authority),
    CHANNEL_SLOT(config.graphics_base),
    CHANNEL_SLOT(config.graphics_bytes),
    CHANNEL_SLOT(generation),
    CHANNEL_SLOT(state),
    CHANNEL_SLOT(error),
    CHANNEL_SLOT(events),
    CHANNEL_SLOT(pc),
    CHANNEL_SLOT(progress),
    CHANNEL_SLOT(error_address),
    CHANNEL_SLOT(pair[0]),
    CHANNEL_SLOT(pair[1]),
    CHANNEL_SLOT(adjacent[0]),
    CHANNEL_SLOT(adjacent[1]),
    CHANNEL_SLOT(phase),
    CHANNEL_SLOT(desc_read),
    CHANNEL_SLOT(desc[0]),
    CHANNEL_SLOT(desc[1]),
    CHANNEL_SLOT(desc[2]),
    CHANNEL_SLOT(desc[3]),
    CHANNEL_SLOT(copy_word),
    CHANNEL_SLOT(flags),
    CHANNEL_SLOT(loop_pc),
    CHANNEL_SLOT(loop_remaining),
    CHANNEL_SLOT(wait_mode),
    CHANNEL_SLOT(wait_operand),
    CHANNEL_SLOT(pcm_address),
    CHANNEL_SLOT(pcm_capacity),
    CHANNEL_SLOT(pcm_head),
    CHANNEL_SLOT(pcm_tail),
    CHANNEL_SLOT(pcm_final),
    CHANNEL_SLOT(pcm_previous_occupancy),
    CHANNEL_SLOT(pcm_slot_reserved),
    CHANNEL_SLOT(draw_surface),
    CHANNEL_SLOT(terminal_intent),
    CHANNEL_SLOT(config.system_target),
    CHANNEL_SLOT(system_kind),
    CHANNEL_SLOT(sample_read),
};
#undef CHANNEL_SLOT

static void save_channels(const ListEngine *engine, uint64_t *words)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const uint8_t *channel = (const uint8_t *)&engine->channels[i];
        for (uint32_t j = 0; j < sizeof channel_slots / sizeof channel_slots[0]; j++) {
            words[i * LS_CHANNEL_WORDS + j] = *(const uint32_t *)(channel + channel_slots[j]);
        }
    }
}

static void save_samples(const ListEngine *engine, uint64_t *words)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const uint32_t *samples = engine->channels[i].sample_words;
        for (uint32_t j = 0; j < LIST_SAMPLE_WORDS; j += 2) {
            *words++ = (uint64_t)samples[j] | (uint64_t)samples[j + 1] << 32;
        }
    }
}

void snapshot_list_save(const Cpu *cpu, uint64_t *words)
{
    const ListEngine *engine = &cpu->list;
    const ListRequest *request = &cpu->list_bus.request;
    bool occupied = request->command != CONS32_BUS_IDLE;
    words[LS_FLAGS] = (occupied && cpu->bus.command != CONS32_BUS_IDLE ? LS_PARKED : 0) |
                      (engine->cooldown_valid ? LS_COOLDOWN : 0);
    words[LS_CURSOR] = engine->normal_channel;
    words[LS_GRANTS] = engine->normal_grants;
    words[LS_TIMED] = engine->timed_channel;
    words[LS_TIMED_GENERATION] = engine->timed_generation;
    words[LS_EDGE] = engine->timed_edge;
    words[LS_LAST_EDGE] = engine->last_timed_edge;
    if (occupied) {
        words[LS_COMMAND] = request->command;
        words[LS_ADDRESS] = request->address;
        words[LS_DATA] = request->data;
        words[LS_LANES] = request->lanes;
        words[LS_WAITED] = cpu->list_bus.waited;
        words[LS_PHASE] = request->phase;
        words[LS_OWNER] = request->channel + 1;
        words[LS_GENERATION] = request->generation;
    }
    words[LS_STREAM] = engine->stream_channel;
    save_channels(engine, words + LS_CHANNELS);
    save_samples(engine, words + LS_SAMPLE);
}

static bool load_channels(ListEngine *engine, const uint64_t *words)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        uint8_t *channel = (uint8_t *)&engine->channels[i];
        for (uint32_t j = 0; j < LS_CHANNEL_WORDS; j++) {
            uint64_t value = words[i * LS_CHANNEL_WORDS + j];
            if (j >= sizeof channel_slots / sizeof channel_slots[0]) {
                if (value != 0) {
                    return false;
                }
            } else {
                if (value > UINT32_MAX) {
                    return false;
                }
                *(uint32_t *)(channel + channel_slots[j]) = (uint32_t)value;
            }
        }
    }
    return true;
}

static void load_samples(ListEngine *engine, const uint64_t *words)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        uint32_t *samples = engine->channels[i].sample_words;
        for (uint32_t j = 0; j < LIST_SAMPLE_WORDS; j += 2) {
            uint64_t pair = *words++;
            samples[j] = (uint32_t)pair;
            samples[j + 1] = (uint32_t)(pair >> 32);
        }
    }
}

static bool load_latch(Cpu *cpu, const uint64_t *words)
{
    bool parked = (words[LS_FLAGS] & LS_PARKED) != 0;
    if (words[LS_COMMAND] == CONS32_BUS_IDLE) {
        for (uint32_t i = LS_ADDRESS; i <= LS_GENERATION; i++) {
            if (words[i] != 0) {
                return false;
            }
        }
        return !parked;
    }
    if (parked != (cpu->bus.command != CONS32_BUS_IDLE) || words[LS_COMMAND] > CONS32_BUS_WRITE ||
        (words[LS_ADDRESS] & 3u) || words[LS_LANES] != 15 || words[LS_WAITED] > 1 ||
        words[LS_OWNER] == 0 || words[LS_OWNER] > LIST_CHANNEL_COUNT ||
        words[LS_PHASE] > LIST_PHASE_SAMPLE_ARMED || words[LS_GENERATION] == 0 ||
        (words[LS_COMMAND] == CONS32_BUS_READ && words[LS_DATA] != 0)) {
        return false;
    }
    cpu->list_bus.waited = (uint32_t)words[LS_WAITED];
    cpu->list_bus.request = (ListRequest){
        .command = (uint32_t)words[LS_COMMAND], .address = (uint32_t)words[LS_ADDRESS],
        .data = (uint32_t)words[LS_DATA], .lanes = (uint32_t)words[LS_LANES],
        .phase = (uint32_t)words[LS_PHASE], .channel = (uint32_t)words[LS_OWNER] - 1,
        .generation = (uint32_t)words[LS_GENERATION],
    };
    return true;
}

bool snapshot_list_load(Cpu *cpu, const uint64_t *words)
{
    for (uint32_t i = 0; i < LS_CHANNELS; i++) {
        if (i != LS_EDGE && i != LS_LAST_EDGE && words[i] > UINT32_MAX) {
            return false;
        }
    }
    bool cooldown = (words[LS_FLAGS] & LS_COOLDOWN) != 0;
    if (words[LS_FLAGS] > (LS_PARKED | LS_COOLDOWN) || words[LS_CURSOR] >= LIST_CHANNEL_COUNT ||
        words[LS_GRANTS] >= 8 || words[LS_TIMED] > LIST_CHANNEL_COUNT ||
        words[LS_STREAM] > LIST_CHANNEL_COUNT || (!cooldown && words[LS_LAST_EDGE] != 0) ||
        (!words[LS_TIMED] && (words[LS_TIMED_GENERATION] || words[LS_EDGE]))) {
        return false;
    }
    cpu->list.normal_channel = (uint32_t)words[LS_CURSOR];
    cpu->list.normal_grants = (uint32_t)words[LS_GRANTS];
    cpu->list.timed_channel = (uint32_t)words[LS_TIMED];
    cpu->list.timed_generation = (uint32_t)words[LS_TIMED_GENERATION];
    cpu->list.timed_edge = words[LS_EDGE];
    cpu->list.last_timed_edge = words[LS_LAST_EDGE];
    cpu->list.stream_channel = (uint32_t)words[LS_STREAM];
    cpu->list.cooldown_valid = cooldown;
    cpu->list_bus.enabled = true;
    load_samples(&cpu->list, words + LS_SAMPLE);
    return load_channels(&cpu->list, words + LS_CHANNELS) && load_latch(cpu, words);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
