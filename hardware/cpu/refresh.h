/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_REFRESH_H
#define CONS32_REFRESH_H

#include "bus_unit.h"

/*
 * The memory refresh rule of bus memory v9 (spec/bus/memory-v9.md, Refresh), for a contract-9
 * CPU. A contract-8 CPU never moves REFRESH_AGE from zero and never denies an issue.
 */
#define REFRESH_MIN UINT32_C(64)
#define REFRESH_DEADLINE UINT32_C(112)
#define REFRESH_DENY (BUS_DENY_OWN | BUS_DENY_PREFETCH)

/*
 * Before the step of an advancing edge: a forced refresh when the age the edge would have
 * reaches the deadline and the latch is free in phase 4 (ruling P1). It denies every CPU issue
 * class and returns true. A halted or faulted CPU does not advance, so it is never forced.
 */
static inline bool refresh_gate(Cpu *cpu, bool latch_free)
{
    if (!cpu->bus_contract_9 || !latch_free || cpu->refresh_age + 1 < REFRESH_DEADLINE ||
        cpu->exec.phase == CONS32_HALTED || cpu->exec.phase == CONS32_FAULTED) {
        return false;
    }
    cpu->list_bus.deny |= REFRESH_DENY;
    cpu->refresh_forcing = true;
    return true;
}

/* An issue was eligible on this edge. Counts as a stall only on a forced refresh edge. */
static inline void refresh_note_ready(Cpu *cpu)
{
    cpu->refresh_denied |= cpu->refresh_forcing;
}

/*
 * After the step of an advancing edge. forced is refresh_gate's result and bus_free_edge says
 * nothing was presented on the edge and nothing was latched by it. A refresh edge zeroes the
 * age; any other advancing edge adds one. Returns whether the edge is a refresh edge, on which
 * the sequencer latches nothing. It counts refresh edges and forced edges that denied an issue.
 */
static inline bool refresh_settle(Cpu *cpu, bool forced, bool bus_free_edge)
{
    if (!cpu->bus_contract_9) {
        return false;
    }
    if (forced) {
        cpu->list_bus.deny &= ~(uint32_t)REFRESH_DENY;
    }
    uint32_t age = cpu->refresh_age + 1;
    bool refresh = forced || (bus_free_edge && age >= REFRESH_MIN);
    cpu->refresh_age = refresh ? 0 : age;
    cpu->refresh_edges += refresh;
    cpu->refresh_stall_edges += forced && cpu->refresh_denied;
    cpu->refresh_forcing = false;
    cpu->refresh_denied = false;
    return refresh;
}

/*
 * edges skipped edges of a parked CPU, all bus-free (ruling P2). The first refresh falls on
 * the first edge whose age reaches REFRESH_MIN, and one more falls every REFRESH_MIN edges.
 */
static inline void refresh_quiet(Cpu *cpu, uint32_t edges)
{
    if (!cpu->bus_contract_9 || edges == 0) {
        return;
    }
    uint32_t age = cpu->refresh_age;
    uint32_t first = age + 1 >= REFRESH_MIN ? 1 : REFRESH_MIN - age;
    cpu->refresh_age = edges < first ? age + edges : (edges - first) % REFRESH_MIN;
    cpu->refresh_edges += edges < first ? 0 : 1 + (edges - first) / REFRESH_MIN;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
