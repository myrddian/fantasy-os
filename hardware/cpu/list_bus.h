/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_BUS_H
#define CONS32_LIST_BUS_H

#include "cpu_state.h"
#include "list_pcm.h"

static inline bool list_bus_occupied(const Cpu *cpu)
{
    return cpu->list_bus.request.command != CONS32_BUS_IDLE;
}

/* Advance CPU execution, decode list state and provision the next shared bus issue.
 * Returns the CPU event. The caller processes post-tick events after this returns. */
uint32_t list_bus_edge(Cpu *cpu, uint64_t reply, uint32_t ram_bytes, bool presented,
                       uint32_t *armed, uint8_t *devices, const ListPcmView *pcm);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
