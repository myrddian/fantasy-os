/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "fault.h"

static void record_refusal(ExecutionState *exec, uint32_t kind, uint32_t address)
{
    if (exec->fault_count == 0) {
        exec->fault_first = address;
        exec->fault_kind = kind;
    }
    if (exec->fault_count < UINT32_MAX) {
        exec->fault_count++;
    }
    exec->fault_reply = kind;
}

void fault_bus_reply(Cpu *cpu, uint64_t response, BusOutcome *ended)
{
    ExecutionState *exec = &cpu->exec;
    bool explicit = ended->purpose == BUS_OWN && exec->decoded.mem != MEM_NONE;
    if (explicit) {
        exec->fault_reply = 0;
    }
    if (!(response & CONS32_BUS_REFUSED) || ended->error) {
        return;
    }
    uint32_t reason = (response >> CONS32_BUS_REFUSAL_SHIFT) & CONS32_BUS_REFUSAL_MASK;
    if (!explicit || reason < CONS32_REFUSAL_DIRECTION || reason > CONS32_REFUSAL_SEALED) {
        ended->error = true;
        return;
    }

    uint32_t kind = reason | (cpu->bus.command == CONS32_BUS_WRITE ? CONS32_FAULT_WRITE : 0);
    record_refusal(exec, kind, ended->address);
    ended->refusal = kind;
    ended->error = exec->fault_control != 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
