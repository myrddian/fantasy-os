/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_INTERNAL_H
#define CONS32_LIST_INTERNAL_H

#include "list_engine.h"

enum list_opcode {
    LIST_END, LIST_MOVE, LIST_WAIT, LIST_COPY, LIST_STREAM, LIST_SIGNAL, LIST_LOOP,
    LIST_JUMP, LIST_PUBLISH, LIST_SAMPLE_BATCH
};

enum {
    LIST_MAX_PAIRS = 4096,
    LIST_MAX_DESCRIPTORS = 256,
    LIST_MAX_DATA_BYTES = 1048576,
    LIST_MAX_COPY_WORDS = LIST_MAX_DATA_BYTES / 4,
    LIST_MAX_PCM_WORDS = 65536,
    LIST_DESCRIPTOR_BYTES = 16,
    LIST_EVENT_MASK = 0x00ffffff
};

static inline uint32_t list_opcode(uint32_t word)
{
    return word >> 28;
}

static inline uint32_t list_argument(uint32_t word)
{
    return word & UINT32_C(0x0fffffff);
}

static inline uint32_t list_move_address(uint32_t word)
{
    return UINT32_C(0xf0000000) | list_argument(word);
}

static inline bool list_channel_active(const ListChannel *channel)
{
    return channel->state >= LIST_ACCEPTED && channel->state <= LIST_DRAINING;
}

bool list_range(uint32_t base, uint32_t bytes, uint32_t address, uint32_t length);
/* Each validator takes the machine's graphics selection: a V2 machine has no graphics scratch
 * claim and keeps only the GRAPHICS endpoints of peripherals v14. */
bool list_config_valid(const ListConfig *config, uint32_t ram_bytes, bool graphics_v2);
bool list_config_conflicts(const ListConfig *config, const ListConfig *other);
bool list_copy_valid(const ListConfig *config, const uint32_t *desc, bool graphics_v2);
bool list_pair_valid(const ListChannel *channel, const uint32_t *words, uint32_t pc);
bool list_move_valid(const ListConfig *config, uint32_t address, bool graphics_v2);
/* list_request under an explicit selection, for validation that reads it from the devices. */
bool list_request_for(const ListEngine *engine, uint32_t index, ListRequest *request,
                      bool graphics_v2);
void list_timing_arm(ListEngine *engine, uint32_t index, const ListDeviceView *now);
void list_timing_tick(ListEngine *engine, uint64_t now);
void list_next(ListChannel *channel, uint32_t pc);
void list_terminal(ListEngine *engine, uint32_t index, uint32_t state, uint32_t error,
                   uint32_t address);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
