/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SNAPSHOT_H
#define CONS32_SNAPSHOT_H

#include "cpu_state.h"
#include "snapshot_list.h"

/* Word indices of CPU block v5 in spec/abi/packed-native-v6.md. */
enum snapshot_word {
    SW_PHASE = 0,
    SW_PC,
    SW_FLAGS,
    SW_FAULT,
    SW_A_OPERAND,
    SW_M_OPERAND,
    SW_DISPATCH_INDEX,
    SW_MIR,
    SW_MIR_VALID,
    SW_CLOCKS,
    SW_RETURN_DEPTH,
    SW_NPC,
    SW_IR,
    SW_IR_ADDRESS,
    SW_NATIVE_MODE,
    SW_QUEUED,
    SW_WAITING,
    SW_NATIVE_COUNT,
    SW_QUEUE_WORD0,
    SW_QUEUE_WORD1,
    SW_POISONED0,
    SW_POISONED1,
    SW_DSP,
    SW_RSP,
    SW_DS_LIMIT,
    SW_DS_BASE,
    SW_RS_LIMIT,
    SW_RS_BASE,
    SW_BUFFERED,
    SW_WRITE_BACK,
    SW_WRITE_BACK_FLOOR,
    SW_BUS_COMMAND,
    SW_BUS_ADDRESS,
    SW_BUS_DATA,
    SW_BUS_LANES,
    SW_BUS_WAITED,
    SW_BUS_PURPOSE,
    SW_IE,
    SW_IRQ,
    SW_FAULT_ADDRESS,
    SW_FAULT_VECTOR,
    SW_PROFILE,
    SW_FAULT_COUNT,
    SW_FAULT_FIRST,
    SW_FAULT_KIND,
    SW_FAULT_CONTROL,
    SW_FAULT_REPLY,
    SW_FAULT_CAUSE,
    SW_CLOCK_HIGH_LATCH,
    SW_NATIVE_OPERAND,
    SW_NATIVE_OPERAND_VALID,
    SW_NATIVE_LENGTH,
    SW_FAULT_PC,
    SW_SCALARS_END,
    SW_STACK = 64,
    SW_A = SW_STACK + CONS32_STACK_BUFFER_WORDS,
    SW_M = SW_A + CONS32_A_WORDS,
    SW_RETURNS = SW_M + CONS32_M_WORDS,
    SW_DISPATCH = SW_RETURNS + CONS32_RETURN_WORDS,
    SW_CONTROL = SW_DISPATCH + CONS32_DISPATCH_WORDS,
    SW_END = SW_CONTROL + CONS32_CONTROL_WORDS
};

/* CPU block v8 of spec/snapshots/format-v19.md appends eight words to the list suffix. */
enum {
    SW_V8 = SW_END + SNAPSHOT_LIST_WORDS,
    SW_BUS_CONTRACT = SW_V8,
    SW_REFRESH_AGE,
    SW_V8_END = SW_V8 + 8
};

/* Both take the whole block (snapshot_contract.c). The load runs after the list suffix is
 * loaded, checks the eight words and sets the contract, the age and the list selection. */
void snapshot_contract_save(const Cpu *cpu, uint64_t *words);
bool snapshot_contract_load(Cpu *cpu, const uint64_t *words);

/* Semantic checks on a candidate CPU assembled from the words. True when the edge procedure could
 * have produced it. */
bool snapshot_consistent(const Cpu *cpu);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
