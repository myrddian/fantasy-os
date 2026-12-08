/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"

#include "video_internal.h"
#include "video_list_queue.h"

/* The descriptor queue, peripherals v11 (ADR 0031 §3). A small fetch machine in front of the
 * register file: over the 48 fetch edges of each entry it reads the descriptor's 24 halves from
 * scratch through the Blitter's own port, one on each odd edge, and on fetch edge 47 it loads the
 * argument registers and admits the entry under the START rules (ruling B-R2'). */

#define QUEUE_RUNNING UINT32_C(1)
#define QUEUE_WAITING UINT32_C(2)
#define QUEUE_CANCELLING UINT32_C(4)
#define QUEUE_FLAGS (QUEUE_RUNNING | QUEUE_WAITING | QUEUE_CANCELLING)
#define QUEUE_RESULT_SHIFT 4
#define QUEUE_RESULT_MASK (UINT32_C(0xf) << QUEUE_RESULT_SHIFT)
#define QUEUE_COUNT_MASK UINT32_C(0xffff0000)

enum {
    DESCRIPTOR_WORDS = 12,
    DESCRIPTOR_LOADED = 8, /* Words 0-7 load BLIT_SRC to BLIT_COLOR in order. */
    DESCRIPTOR_COLOR = 7,
    DESCRIPTOR_MODE = 8,
    DESCRIPTOR_END_XY = 9,
    DESCRIPTOR_START = 10,
    DESCRIPTOR_NEXT = 11,
};

static uint32_t queue_status(const uint8_t *state)
{
    return video_read(state, VIDEO_BLIT_QUEUE_STATUS);
}

static uint32_t remaining(const uint8_t *state)
{
    return video_extension_read(state, VIDEO_BLIT_REMAINING);
}

bool video_blit_busy(const uint8_t *state)
{
    return remaining(state) != 0 ||
           (queue_status(state) & (QUEUE_RUNNING | QUEUE_WAITING)) == QUEUE_RUNNING;
}

bool video_blit_status_busy(const uint8_t *state)
{
    return remaining(state) != 0 || (queue_status(state) & QUEUE_RUNNING) != 0;
}

bool video_blit_queue_address_valid(uint32_t address)
{
    return (address & 3) == 0 && address >= CONS32_BLIT_SCRATCH_BASE &&
           address - CONS32_BLIT_SCRATCH_BASE <=
               CONS32_BLIT_SCRATCH_BYTES - VIDEO_BLIT_DESCRIPTOR_BYTES;
}

static uint32_t buffer_read(const uint8_t *state, uint32_t index)
{
    return video_read(state, (enum video_word)(VIDEO_BLIT_QUEUE_BUFFER + index));
}

static void buffer_write(uint8_t *state, uint32_t index, uint32_t value)
{
    video_write(state, (enum video_word)(VIDEO_BLIT_QUEUE_BUFFER + index), value);
}

static void fetch_clear(uint8_t *state)
{
    video_write(state, VIDEO_BLIT_QUEUE_FETCH, 0);
    for (uint32_t i = 0; i < DESCRIPTOR_WORDS; i++) {
        buffer_write(state, i, 0);
    }
}

/* Ends the queue with a result, keeping the count, and raises source 7 once for the queue. */
static void end_queue(uint8_t *state, uint32_t result)
{
    uint32_t count = queue_status(state) & QUEUE_COUNT_MASK;
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, count | result << QUEUE_RESULT_SHIFT);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, 0);
    fetch_clear(state);
    irq_raise(state, IRQ_BLIT);
}

/* The values that a write of the same registers, or of BLIT_START, would refuse. */
static bool descriptor_valid(const uint32_t *words)
{
    uint32_t operation = words[DESCRIPTOR_START];
    uint32_t next = words[DESCRIPTOR_NEXT];
    return words[DESCRIPTOR_COLOR] <= 0xff &&
           video_word_valid(VIDEO_BLIT_MODE, words[DESCRIPTOR_MODE]) &&
           operation >= VIDEO_BLIT_COPY && operation <= VIDEO_BLIT_LINE &&
           (next == 0 || video_blit_queue_address_valid(next));
}

static void save_arguments(const uint8_t *state, uint32_t words[10])
{
    for (uint32_t i = 0; i < DESCRIPTOR_LOADED; i++) {
        words[i] = video_extension_read(state, VIDEO_BLIT_SRC + i);
    }
    words[DESCRIPTOR_MODE] = video_read(state, VIDEO_BLIT_MODE);
    words[DESCRIPTOR_END_XY] = video_read(state, VIDEO_BLIT_END_XY);
}

static void load_arguments(uint8_t *state, const uint32_t *words)
{
    for (uint32_t i = 0; i < DESCRIPTOR_LOADED; i++) {
        video_extension_write(state, VIDEO_BLIT_SRC + i, words[i]);
    }
    video_write(state, VIDEO_BLIT_MODE, words[DESCRIPTOR_MODE]);
    video_write(state, VIDEO_BLIT_END_XY, words[DESCRIPTOR_END_XY]);
}

/* The last fetch edge: the buffered descriptor is checked, loaded and admitted. */
static void admit_buffered(uint8_t *state, bool guarded, uint32_t draw_pins)
{
    uint32_t words[DESCRIPTOR_WORDS];
    for (uint32_t i = 0; i < DESCRIPTOR_WORDS; i++) {
        words[i] = buffer_read(state, i);
    }
    fetch_clear(state);
    uint32_t address = video_read(state, VIDEO_BLIT_QUEUE_NEXT);
    if (!descriptor_valid(words) ||
        (guarded && !video_list_queue_descriptor(state, address, words[DESCRIPTOR_NEXT]))) {
        end_queue(state, VIDEO_BLIT_QUEUE_INVALID);
        return;
    }

    uint32_t previous[10];
    if (guarded) {
        save_arguments(state, previous);
    }
    load_arguments(state, words);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, words[DESCRIPTOR_NEXT]);
    enum video_blit_result result =
        video_blit_issue(state, words[DESCRIPTOR_START], VIDEO_BLIT_DESCRIPTOR_EDGES, guarded,
                         draw_pins);
    if (result != VIDEO_BLIT_ACCEPTED) {
        /* A guarded pointer or footprint failure rejects the descriptor itself. */
        if (guarded && result == VIDEO_BLIT_QUEUE_INVALID) {
            load_arguments(state, previous);
        }
        end_queue(state, result);
    } else if (remaining(state) == 0) {
        video_blit_queue_retire(state);
    }
}

/* Fetch edge k (0-47) of a descriptor (ruling B-R2'). Half h, the 16 bits at byte 2h, is read in
 * the tick of odd edge k = 2h + 1, after that edge's bus transaction, so a CPU write to it commits
 * in time only on that edge or earlier. The descriptor area is not locked. */
static void fetch_edge(uint8_t *state, uint32_t edge, bool guarded, uint32_t draw_pins)
{
    if (edge & 1) {
        uint32_t half = edge / 2;
        uint32_t address = video_read(state, VIDEO_BLIT_QUEUE_NEXT) + 2 * half;
        const uint8_t *bytes =
            state + CONS32_BLIT_SCRATCH_OFFSET + (address - CONS32_BLIT_SCRATCH_BASE);
        uint32_t value = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8;
        uint32_t word = buffer_read(state, half / 2);
        buffer_write(state, half / 2, word | value << (16 * (half & 1)));
    }
    if (edge + 1 == VIDEO_BLIT_DESCRIPTOR_EDGES) {
        admit_buffered(state, guarded, draw_pins);
    } else {
        video_write(state, VIDEO_BLIT_QUEUE_FETCH, edge + 1);
    }
}

uint64_t video_blit_queue_write(uint8_t *state, uint32_t address)
{
    if (!video_blit_queue_address_valid(address)) {
        return BUS_REFUSAL(VALUE);
    }
    if (video_blit_status_busy(state)) {
        uint32_t current = queue_status(state) & ~QUEUE_RESULT_MASK;
        video_write(state, VIDEO_BLIT_QUEUE_STATUS, current | UINT32_C(1) << QUEUE_RESULT_SHIFT);
        return CONS32_BUS_READY;
    }

    /* The first fetch edge is the tick of this edge, or of the next vertical blank. Control bit 0
     * is one-shot: the queue that waits clears it (ruling B-R19). */
    bool wait = (video_read(state, VIDEO_BLIT_QUEUE_CONTROL) & 1) != 0;
    if (wait) {
        video_write(state, VIDEO_BLIT_QUEUE_CONTROL, 0);
    }
    video_write(state, VIDEO_BLIT_QUEUE, address);
    video_write(state, VIDEO_BLIT_QUEUE_NEXT, address);
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, QUEUE_RUNNING | (wait ? QUEUE_WAITING : 0));
    return CONS32_BUS_READY;
}

bool video_blit_queue_edge_due(const uint8_t *state)
{
    uint32_t flags = queue_status(state) & (QUEUE_RUNNING | QUEUE_WAITING);
    return flags == QUEUE_RUNNING && remaining(state) == 0;
}

bool video_blit_queue_step(uint8_t *state, bool list_enabled, uint32_t draw_pins)
{
    if (!video_blit_queue_edge_due(state)) {
        return false;
    }
    bool guarded = list_enabled && video_list_queue_claimed(state);
    fetch_edge(state, video_read(state, VIDEO_BLIT_QUEUE_FETCH), guarded, draw_pins);
    return true;
}

bool video_blit_queue_retire(uint8_t *state)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_RUNNING) == 0) {
        return false;
    }
    /* The count wraps modulo 2^16. */
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current + (UINT32_C(1) << 16));
    if ((current & QUEUE_CANCELLING) || video_read(state, VIDEO_BLIT_QUEUE_NEXT) == 0) {
        end_queue(state, 0);
    }
    return true;
}

/* Called after the vertical blank has published and serviced flips. The vertical-blank edge is the
 * first fetch edge of the first descriptor. */
void video_blit_queue_vblank(uint8_t *state, bool list_enabled, uint32_t draw_pins)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_WAITING) == 0) {
        return;
    }
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current & ~QUEUE_WAITING);
    video_blit_tick(state, list_enabled, draw_pins);
}

/* GRAPHICS_RELEASE: an entry in flight keeps its schedule and the queue ends when it retires. A
 * fetch in progress is abandoned. */
void video_blit_queue_release(uint8_t *state)
{
    uint32_t current = queue_status(state);
    if ((current & QUEUE_RUNNING) == 0) {
        return;
    }
    if ((current & QUEUE_WAITING) || remaining(state) == 0) {
        end_queue(state, 0);
        return;
    }
    video_write(state, VIDEO_BLIT_QUEUE_STATUS, current | QUEUE_CANCELLING);
}

bool video_blit_queue_status_valid(uint32_t value)
{
    uint32_t flags = value & QUEUE_FLAGS;
    uint32_t result = (value & QUEUE_RESULT_MASK) >> QUEUE_RESULT_SHIFT;
    bool flags_valid = flags == 0 || flags == QUEUE_RUNNING ||
                       flags == (QUEUE_RUNNING | QUEUE_WAITING) ||
                       flags == (QUEUE_RUNNING | QUEUE_CANCELLING);
    return (value & ~(QUEUE_COUNT_MASK | QUEUE_RESULT_MASK | QUEUE_FLAGS)) == 0 &&
           result <= VIDEO_BLIT_QUEUE_INVALID && flags_valid;
}

/* A fetch that has completed `edges` edges has read the halves below edges / 2; the rest of the
 * buffer is zero. */
static bool buffer_valid(const uint8_t *state, uint32_t edges)
{
    uint32_t halves = edges / 2;
    for (uint32_t i = 0; i < DESCRIPTOR_WORDS; i++) {
        uint32_t word = buffer_read(state, i);
        if (2 * i + 1 >= halves && (word >> 16) != 0) {
            return false;
        }
        if (2 * i >= halves && (word & 0xffff) != 0) {
            return false;
        }
    }
    return true;
}

/* The words agree with each other and with the countdown. BLIT_EDGES is checked with the blit. */
bool video_blit_queue_valid(const uint8_t *state)
{
    uint32_t flags = queue_status(state) & QUEUE_FLAGS;
    uint32_t next = video_read(state, VIDEO_BLIT_QUEUE_NEXT);
    uint32_t fetch = video_read(state, VIDEO_BLIT_QUEUE_FETCH);
    bool in_flight = remaining(state) != 0;
    if (fetch >= VIDEO_BLIT_DESCRIPTOR_EDGES || !buffer_valid(state, fetch)) {
        return false;
    }
    if ((flags & QUEUE_RUNNING) == 0) {
        return next == 0 && fetch == 0;
    }
    if (flags & QUEUE_WAITING) {
        return next != 0 && !in_flight && fetch == 0;
    }
    if (in_flight) {
        return fetch == 0;
    }
    return next != 0 && (flags & QUEUE_CANCELLING) == 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
