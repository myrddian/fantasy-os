/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_ENGINE_H
#define CONS32_LIST_ENGINE_H

#include "cons32.h"

#include <stdbool.h>

#define LIST_CHANNEL_COUNT 4u
#define LIST_CONTROL_BASE UINT32_C(0xf005e000)
#define LIST_CONTROL_SIZE UINT32_C(0x1000)
#define LIST_STAGE_BASE (LIST_CONTROL_BASE + UINT32_C(0x800))
#define LIST_STAGE_WORDS 328u
#define LIST_SAMPLE_WORDS 128u
#define LIST_SAMPLE_MASK UINT32_C(0x00ff0000)

enum list_state {
    LIST_IDLE, LIST_ACCEPTED, LIST_RUNNING, LIST_WAITING, LIST_ARMED, LIST_STREAM_BOUND,
    LIST_PRIMING, LIST_PLAYING, LIST_DRAINING, LIST_DONE, LIST_CANCELLED, LIST_ERROR
};

enum list_phase {
    LIST_PHASE_INACTIVE, LIST_PHASE_PAIR0, LIST_PHASE_PAIR1, LIST_PHASE_DECODE,
    LIST_PHASE_ADJACENT0, LIST_PHASE_ADJACENT1, LIST_PHASE_WAIT, LIST_PHASE_DESCRIPTOR,
    LIST_PHASE_COPY_READ, LIST_PHASE_COPY_WRITE, LIST_PHASE_PCM_READ, LIST_PHASE_TIMED_MOVE,
    LIST_PHASE_PUBLISH, LIST_PHASE_QUEUE_DRAIN, LIST_PHASE_DISK_WAIT,
    LIST_PHASE_SAMPLE_READ, LIST_PHASE_SAMPLE_ARMED
};

enum list_priority { LIST_NORMAL, LIST_URGENT, LIST_CRITICAL, LIST_TIMED };

enum list_error {
    LIST_INVALID = 1, LIST_RANGE, LIST_ENDPOINT, LIST_LATE, LIST_OVERLAP, LIST_BUSY, LIST_QUEUE
};

enum list_event {
    LIST_EVENT_DONE = 1u << 16,
    LIST_EVENT_ERROR = 1u << 17,
    LIST_EVENT_CANCELLED = 1u << 18,
    LIST_EVENT_BOUND = 1u << 19,
    LIST_EVENT_STARTED = 1u << 20,
    LIST_EVENT_HALF = 1u << 21,
    LIST_EVENT_UNDERRUN = 1u << 22,
    LIST_EVENT_PUBLISHED = 1u << 23
};

enum list_flags {
    LIST_WORD0 = 1u << 0, LIST_WORD1 = 1u << 1, LIST_ADJACENT0 = 1u << 2,
    LIST_ADJACENT1 = 1u << 3, LIST_WAIT_URGENT = 1u << 4, LIST_PCM_SEALED = 1u << 5,
    LIST_GLYPH_CLAIM = 1u << 6
};

enum list_authority {
    LIST_SOUND = 1u, LIST_GRAPHICS = 2u, LIST_AUTHORITY_DISK = 4u, LIST_AUTHORITY_CONSOLE = 8u
};

enum list_system_kind { LIST_SYSTEM_NONE, LIST_SYSTEM_DISK, LIST_SYSTEM_CONSOLE };

typedef struct {
    uint32_t list_base, list_count, desc_base, desc_count, data_base, data_bytes;
    uint32_t authority, graphics_base, graphics_bytes, system_target;
} ListConfig;

typedef struct {
    ListConfig config;
    uint32_t generation, state, error, events, pc, progress, error_address;
    uint32_t pair[2], adjacent[2], phase;
    uint32_t desc_read, desc[4], copy_word, flags, loop_pc, loop_remaining;
    uint32_t wait_mode, wait_operand;
    uint32_t pcm_address, pcm_capacity, pcm_head, pcm_tail, pcm_final;
    uint32_t pcm_previous_occupancy, pcm_slot_reserved;
    uint32_t draw_surface, terminal_intent, system_kind;
    uint32_t sample_read, sample_words[LIST_SAMPLE_WORDS];
} ListChannel;

typedef struct {
    ListChannel channels[LIST_CHANNEL_COUNT];
    uint64_t timed_edge, last_timed_edge;
    uint32_t normal_channel, normal_grants, timed_channel, timed_generation;
    uint32_t stream_channel;
    bool cooldown_valid;
    /* Machine-owned, not snapshot state: true on a Graphics V2 machine. The machine loop copies
     * it from the device array at the start of every list edge, and a restore seeds it from the
     * block's bus contract. */
    bool graphics_v2;
} ListEngine;

/* Machine-owned observations for one advancing edge. They are not retained by the engine. */
typedef struct {
    uint64_t clocks;
    uint32_t ram_bytes, sample, sound_phase, frame, fifo_words, underruns;
    bool vblank, blitter_idle, pcm_bound;
    /* The CPU bus contract is 9: SYSTEM_FEATURES bit 3. */
    bool contract_9;
} ListDeviceView;

typedef struct {
    uint32_t channel, generation, phase, priority, command, address, data, lanes;
} ListRequest;

bool list_control_peek(const ListEngine *engine, const ListDeviceView *view, uint32_t address,
                       uint32_t *value);
uint64_t list_control_access(ListEngine *engine, uint8_t *devices, const ListDeviceView *view,
                             uint32_t command, uint32_t address, uint32_t data, uint32_t lanes,
                             uint32_t profile);
bool list_irq_pending(const ListEngine *engine);
bool list_active(const ListEngine *engine);

/* Decode one local phase per channel. The returned bit mask identifies WAITs armed on this edge. */
uint32_t list_step(ListEngine *engine);
/* The arm view has the previous clock count and device state just before ticking.
 * The after view has the advancing edge's clock, device state and vblank pulse. */
void list_events(ListEngine *engine, const ListDeviceView *at_arm, const ListDeviceView *after_tick,
                 uint32_t armed_this_edge);
/* Looking for a candidate has no effect. The bus owns arbitration, latching and the wait count. */
bool list_request(const ListEngine *engine, uint32_t channel, ListRequest *request);
/* Only the response for the still-current generation and phase can complete a list access. */
void list_complete(ListEngine *engine, const ListRequest *request, uint64_t reply);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
