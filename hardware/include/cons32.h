/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_H
#define CONS32_H

#include <stdbool.h>
#include <stdint.h>

#define CONS32_ABI_VERSION UINT32_C(22)
#define CONS32_CONTROL_WORDS UINT32_C(4096)
#define CONS32_A_WORDS UINT32_C(256)
#define CONS32_M_WORDS UINT32_C(16)
#define CONS32_DISPATCH_WORDS UINT32_C(1024)
#define CONS32_DISPATCH_UNSET UINT16_C(4096)
#define CONS32_RETURN_WORDS UINT32_C(32)
#define CONS32_STACK_BUFFER_WORDS UINT32_C(64)
#define CONS32_PREFETCH_WORDS UINT32_C(2)
/* RAM is a whole number of CONS32_RAM_UNIT_BYTES from CONS32_RAM_BYTES, the default, up to
 * CONS32_RAM_MAX_BYTES (spec/bus/memory-v5.md). */
#define CONS32_RAM_BYTES UINT32_C(0x01000000)
#define CONS32_RAM_MAX_BYTES UINT32_C(0x10000000)
#define CONS32_RAM_UNIT_BYTES UINT32_C(0x00100000)
#define CONS32_ROM_BYTES UINT32_C(0x00020000)
#define CONS32_ROM_BASE UINT32_C(0xfffe0000)
#define CONS32_BUS_READY (UINT64_C(1) << 32)
#define CONS32_BUS_ERROR (UINT64_C(1) << 33)
/* Bus v8 lock certificate is the exact reply ERROR without READY or payload. */
#define CONS32_BUS_LOCK_WAIT CONS32_BUS_ERROR
#define CONS32_BUS_REFUSED (UINT64_C(1) << 34)
#define CONS32_BUS_REFUSAL_SHIFT UINT32_C(40)
#define CONS32_BUS_REFUSAL_MASK UINT32_C(0xff)
#define CONS32_FAULT_WRITE UINT32_C(0x100)

enum cons32_bus_profile { CONS32_BUS_PROFILE_LEGACY, CONS32_BUS_PROFILE_V5_1 };
enum cons32_refusal {
    CONS32_REFUSAL_DIRECTION = 1,
    CONS32_REFUSAL_WIDTH,
    CONS32_REFUSAL_VALUE,
    CONS32_REFUSAL_BUSY,
    CONS32_REFUSAL_FULL,
    CONS32_REFUSAL_LOCKED,
    CONS32_REFUSAL_SEALED
};
/* CPU block v8 of spec/snapshots/format-v19.md: block v7, then the bus contract, REFRESH_AGE and
 * six reserved words. */
#define CONS32_CPU_SNAPSHOT_WORDS UINT32_C(6024)

enum cons32_bus_command { CONS32_BUS_IDLE, CONS32_BUS_READ, CONS32_BUS_WRITE };

/* Values 1 and 5 are retired and never reported. */
enum cons32_phase {
    CONS32_FETCH = 0,
    CONS32_EXECUTE = 2,
    CONS32_HALTED = 3,
    CONS32_FAULTED = 4,
    CONS32_BUS_WAIT = 6,
    CONS32_INTERRUPT_WAIT = 7
};

enum cons32_signal {
    CONS32_MICRO_PC,
    CONS32_PHASE,
    CONS32_FLAGS,
    CONS32_CLOCKS,
    CONS32_FAULT,
    CONS32_INSTRUCTION,
    CONS32_A_OPERAND,
    CONS32_M_OPERAND,
    CONS32_DISPATCH_INDEX,
    CONS32_RETURN_DEPTH,
    CONS32_NPC,
    CONS32_IR,
    CONS32_DSP,
    CONS32_RSP,
    CONS32_TOS,
    CONS32_NOS,
    CONS32_BUFFERED,
    CONS32_PREFETCHED,
    CONS32_NATIVE_MODE,
    CONS32_NATIVE_COUNT,
    CONS32_DS_LIMIT,
    CONS32_DS_BASE,
    CONS32_RS_LIMIT,
    CONS32_RS_BASE,
    CONS32_IR_ADDRESS,
    CONS32_IE,
    CONS32_IRQ,
    CONS32_FAULT_ADDRESS,
    CONS32_FAULT_VECTOR,
    CONS32_BUS_PROFILE,
    CONS32_FAULT_COUNT,
    CONS32_FAULT_FIRST,
    CONS32_FAULT_KIND,
    CONS32_FAULT_CONTROL,
    CONS32_FAULT_REPLY,
    CONS32_FAULT_CAUSE,
    CONS32_CLOCK_HIGH_LATCH,
    CONS32_NATIVE_LENGTH,
    CONS32_NATIVE_OPERAND,
    CONS32_NATIVE_OPERAND_VALID,
    CONS32_FAULT_PC,
    /* Host observation only (ABI v18): not architectural, not in snapshots, zeroed by reset. */
    CONS32_IDLE_EDGES,
    CONS32_IDLE_PREFETCH_EDGES,
    CONS32_IDLE_EMPTY_EDGES,
    /* ABI v22. The first two are architectural; the counts are host-only and zeroed by reset. */
    CONS32_BUS_CONTRACT,
    CONS32_REFRESH_AGE,
    CONS32_REFRESH_EDGES,
    CONS32_REFRESH_STALL_EDGES
};

enum cons32_event { CONS32_IDLE, CONS32_ADVANCED, CONS32_RETIRED, CONS32_TRAPPED };

enum cons32_fault {
    CONS32_NO_FAULT,
    CONS32_BAD_INSTRUCTION,
    CONS32_PC_OVERFLOW,
    CONS32_DISPATCH_OVERFLOW,
    CONS32_DISPATCH_MISSING,
    CONS32_RETURN_OVERFLOW,
    CONS32_RETURN_UNDERFLOW,
    CONS32_MEMORY_ERROR,
    CONS32_MICRO_TRAP
};

enum cons32_flag { CONS32_ZERO = 1, CONS32_NEGATIVE = 2, CONS32_CARRY = 4 };

enum cons32_bank { CONS32_A, CONS32_M };

uint32_t cons32_cpu_abi_version(void);
uint32_t cons32_cpu_size(void);
uint32_t cons32_cpu_alignment(void);

/* The caller supplies aligned storage of at least cons32_cpu_size() bytes. */
void cons32_cpu_init(void *state);
/* Selects the bus contract: 8 (the init default) or 9, which sets SYSTEM_FEATURES bit 3 and
 * belongs with a Graphics V2 machine. Returns 1, or 0 for any other value and changes nothing.
 * Reset and program load preserve it. */
uint32_t cons32_cpu_configure(void *state, uint32_t bus_contract);
/* Warm reset clears execution state and preserves both stores. */
void cons32_cpu_reset(void *state);
uint32_t cons32_cpu_tick(void *state);
/* Tick with the sampled bus response. Bits 31:0 carry read data. */
uint32_t cons32_cpu_tick_bus(void *state, uint64_t response);
/* Sets the IRQ sample before an edge: zero clears it, any other level sets it. */
void cons32_cpu_set_irq(void *state, uint32_t level);
/* Returns the command and fills the outputs, which are zero when idle. */
uint32_t cons32_cpu_bus_request(const void *state, uint32_t *address, uint32_t *data,
                                uint32_t *lanes, uint32_t *waited);
/* Notify the CPU after a host write to a validated non-wrapping range of guest RAM. */
void cons32_cpu_snoop_ram_write(void *state, uint32_t address, uint32_t length);
/* Evaluate and commit the memory side of one edge. Buffers are caller-owned, and ram holds
 * ram_bytes bytes, a RAM size the bus accepts. */
uint64_t cons32_memory_cycle(uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes, uint32_t command,
                             uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited);
/* Both buffers hold CONS32_CPU_SNAPSHOT_WORDS entries and do not alias CPU state. */
void cons32_cpu_save(const void *state, uint64_t *words);
uint32_t cons32_cpu_restore(void *state, const uint64_t *words);

/* A successful replacement resets execution. Invalid images leave all state unchanged.
 * The non-overlapping input arrays must have CONS32_CONTROL_WORDS and CONS32_DISPATCH_WORDS
 * entries.
 */
uint32_t cons32_cpu_load_program(void *state, const uint64_t *control, const uint16_t *dispatch);
/* Compatibility entry point for the sole CPU profile CONS32_BUS_PROFILE_V5_1. */
uint32_t cons32_cpu_load_program_profile(void *state, const uint64_t *control,
                                        const uint16_t *dispatch, uint32_t profile);
/* Returns one on success and zero on an invalid word, address or phase. */
uint32_t cons32_cpu_write_control(void *state, uint32_t address, uint64_t word);
uint32_t cons32_cpu_write_dispatch(void *state, uint32_t address, uint32_t target);
/* Observations with an invalid selector or address return zero. */
uint64_t cons32_cpu_read_control(const void *state, uint32_t address);
uint32_t cons32_cpu_read_dispatch(const void *state, uint32_t address);
uint32_t cons32_cpu_read_scratch(const void *state, uint32_t bank, uint32_t address);
uint64_t cons32_cpu_observe(const void *state, uint32_t signal);
/* On-chip data stack entry index (0 is TOS). False, with *value zero, at or past the depth on
 * chip. Deeper entries are in host RAM at their home addresses. */
bool cons32_cpu_stack_buffer(const void *state, uint32_t index, uint32_t *value);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
