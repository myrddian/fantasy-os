/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_BUS_IDLE_H
#define CONS32_BUS_IDLE_H

#include "refresh.h"
#include "sequencer.h"

/*
 * Counts an edge the sequencer advanced. presented is whether a transaction was presented on
 * it. A free edge is idle unless it latched a transaction for the MIR (own, fill or spill): a
 * transaction latched on this edge is not presented until the next. Branch-free, so the count
 * costs the emulator two adds and no mispredicted branches.
 */
static inline void bus_idle_count(Cpu *cpu, bool presented)
{
    uint64_t unpresented = !presented;
    cpu->idle.empty += unpresented & (cpu->bus.command == CONS32_BUS_IDLE);
    cpu->idle.prefetch += unpresented & (cpu->bus.purpose == BUS_PREFETCH);
}

/*
 * One sequencer edge with the refresh rule and the bus-idle count, for cons32_cpu_tick_bus.
 * cons32_machine_run in hardware/memory/machine_run.c inlines the same sequence with its own
 * copy of the bus: keep the two in step.
 */
static inline uint32_t bus_idle_edge(Cpu *cpu, uint64_t response)
{
    bool presented = cpu->bus.command != CONS32_BUS_IDLE;
    bool forced = refresh_gate(cpu, !presented || (response & CONS32_BUS_READY));
    uint32_t event = cons32_sequencer_edge(cpu, response);
    if (event != CONS32_IDLE) {
        refresh_settle(cpu, forced, !presented && cpu->bus.command == CONS32_BUS_IDLE);
        bus_idle_count(cpu, presented);
    }
    return event;
}

/*
 * Edges the machine loop skips in Interrupt_Wait: the bus is free and nothing is latched, so
 * each is bus-free for the refresh rule.
 */
static inline void bus_idle_quiet(Cpu *cpu, uint32_t edges)
{
    cpu->idle.empty += edges;
    refresh_quiet(cpu, edges);
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
