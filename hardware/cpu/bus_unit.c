/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "bus_unit.h"

#include "fault.h"

#define FULL_LANES UINT32_C(0xf)
#define BYTE_MASK UINT32_C(0xff)

bool bus_free(const Cpu *cpu)
{
    return cpu->bus.command == CONS32_BUS_IDLE;
}

void bus_latch(Cpu *cpu, enum bus_purpose purpose, uint32_t command, uint32_t address,
               uint32_t data, uint32_t lanes)
{
    cpu->bus = (BusState){
        .command = command,
        .address = address,
        .data = data,
        .lanes = lanes,
        .waited = 0,
        .purpose = purpose,
    };
}

BusOutcome bus_sample(Cpu *cpu, uint64_t response)
{
    BusOutcome outcome = {0};
    if (bus_free(cpu)) {
        return outcome;
    }
    if (!(response & CONS32_BUS_READY)) {
        cpu->bus.waited += !cpu->list_bus.enabled || cpu->bus.waited != UINT32_MAX;
        return outcome;
    }
    outcome.purpose = cpu->bus.purpose;
    outcome.error = (response & CONS32_BUS_ERROR) != 0;
    outcome.data = (uint32_t)response;
    outcome.address = cpu->bus.address;
    fault_bus_reply(cpu, response, &outcome);
    cpu->bus = (BusState){0};
    return outcome;
}

static uint32_t byte_shift(uint32_t address)
{
    return 8u * (address & 3u);
}

BusRequest bus_memory_request(const Microinstruction *ins, uint32_t address, uint32_t m)
{
    uint32_t word = address & ~UINT32_C(3);
    switch (ins->mem) {
    case MEM_LOAD: return (BusRequest){CONS32_BUS_READ, address, 0, FULL_LANES};
    case MEM_STORE: return (BusRequest){CONS32_BUS_WRITE, address, m, FULL_LANES};
    case MEM_LOADB: return (BusRequest){CONS32_BUS_READ, word, 0, FULL_LANES};
    default:
        return (BusRequest){CONS32_BUS_WRITE, word, (m & BYTE_MASK) << byte_shift(address),
                            UINT32_C(1) << (address & 3u)};
    }
}

uint32_t bus_loaded_value(const Microinstruction *ins, uint32_t address, uint32_t word)
{
    return ins->mem == MEM_LOADB ? (word >> byte_shift(address)) & BYTE_MASK : word;
}

uint32_t cons32_cpu_bus_request(const void *state, uint32_t *address, uint32_t *data,
                                uint32_t *lanes, uint32_t *waited)
{
    const Cpu *cpu = state;
    *address = cpu->bus.address;
    *data = cpu->bus.data;
    *lanes = cpu->bus.lanes;
    *waited = cpu->bus.waited;
    return cpu->bus.command;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
