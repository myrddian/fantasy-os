/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

/* The stack slots (spec/abi/kernel-v2.md#memory-map), in the top 2 MiB of RAM. Slot i is the
 * data stack T − 200000h + i·4000h and the return stack T − 100000h + i·4000h, 16 KiB each, where
 * T is RAM_SIZE, read once by slots_init. A slot's limit is its lowest address and its base the
 * address 16 KiB above, and both stacks grow down. */

static uint32_t data_slots_start;
static uint32_t return_slots_start;

/* Places the slots from RAM_SIZE. _start calls it before it moves onto slot 0. */
void slots_init(void)
{
    data_slots_start = RAM_END - STACK_SLOTS_BYTES;
    return_slots_start = data_slots_start + SLOT_COUNT * SLOT_SIZE;
}

uint32_t slot_data_limit(uint32_t slot)
{
    return data_slots_start + slot * SLOT_SIZE;
}

uint32_t slot_return_limit(uint32_t slot)
{
    return return_slots_start + slot * SLOT_SIZE;
}

/* Builds a context in slot's stacks that starts at entry with the given IE, as a fresh context
 * of __builtin_switch_context_v5: the return stack holds the entry, FP is RS_BASE and the
 * data stack is empty. entry must never return. */
void slots_fresh_context(uint32_t slot, void (*entry)(void), uint32_t ie, uint32_t *context)
{
    uint32_t ds_limit = slot_data_limit(slot);
    uint32_t rs_limit = slot_return_limit(slot);
    uint32_t rs_base = rs_limit + SLOT_SIZE;

    if (slot >= SLOT_COUNT) {
        Panic("slots_fresh_context: no such slot");
    }
    *(uint32_t *)(rs_base - 4u) = (uint32_t)entry;
    context[CONTEXT_DSP] = ds_limit + SLOT_SIZE;
    context[CONTEXT_RSP] = rs_base - 4u;
    context[CONTEXT_FP] = rs_base;
    context[CONTEXT_DS_LIMIT] = ds_limit;
    context[CONTEXT_DS_BASE] = ds_limit + SLOT_SIZE;
    context[CONTEXT_RS_LIMIT] = rs_limit;
    context[CONTEXT_RS_BASE] = rs_base;
    context[CONTEXT_IE] = ie;
    pair_reset_context(context);
#if __CONS32_PROFILE__
    context[CONTEXT_FAULT_COUNT] = 0;
    context[CONTEXT_FAULT_FIRST] = 0;
    context[CONTEXT_FAULT_KIND] = 0;
    context[CONTEXT_FAULT_CONTROL] = slot == 0;
    context[CONTEXT_CLOCK_HIGH_LATCH] = 0;
#endif
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
