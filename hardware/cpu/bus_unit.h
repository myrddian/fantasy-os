/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_BUS_UNIT_H
#define CONS32_BUS_UNIT_H

#include "cpu_state.h"

/* One bus request as presented to memory or a device. */
typedef struct {
    uint32_t command, address, data, lanes;
} BusRequest;

/*
 * What step 1 of an edge ended. purpose is BUS_NONE when nothing was ready. address is the
 * ended transaction's bus address.
 */
typedef struct {
    uint32_t purpose;
    bool error;
    uint32_t data, address, refusal;
} BusOutcome;

enum bus_issue_gate { BUS_DENY_OWN = 1, BUS_DENY_PREFETCH = 2 };

/* True when no transaction is latched. */
bool bus_free(const Cpu *cpu);

/* Latches a transaction with a zero wait counter on a free bus. It is presented next edge. */
void bus_latch(Cpu *cpu, enum bus_purpose purpose, uint32_t command, uint32_t address,
               uint32_t data, uint32_t lanes);

/*
 * Step 1: samples the response of the latched transaction. Not ready increments the wait
 * counter. Ready, with or without ERROR, ends the transaction and frees the bus.
 */
BusOutcome bus_sample(Cpu *cpu, uint64_t response);

/* The request for a MEM microword, from the ALU result (address) and the M operand. */
BusRequest bus_memory_request(const Microinstruction *ins, uint32_t address, uint32_t m);

/* The value LOAD or LOADB writes to the destination, from the bus word. */
uint32_t bus_loaded_value(const Microinstruction *ins, uint32_t address, uint32_t word);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
