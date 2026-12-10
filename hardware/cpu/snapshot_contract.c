/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "snapshot.h"

#include "list_bus.h"
#include "refresh.h"

/*
 * The eight words CPU block v8 appends (spec/snapshots/format-v19.md, CPU block v8): the bus
 * contract, REFRESH_AGE and six reserved words.
 */

/* A forced refresh happens by age REFRESH_DEADLINE + 3 at the latest: no stored age reaches it. */
#define REFRESH_AGE_END (REFRESH_DEADLINE + 3)

void snapshot_contract_save(const Cpu *cpu, uint64_t *words)
{
    for (uint32_t i = SW_V8; i < SW_V8_END; i++) {
        words[i] = 0;
    }
    words[SW_BUS_CONTRACT] = cpu->bus_contract_9 ? 9 : 8;
    words[SW_REFRESH_AGE] = cpu->refresh_age;
}

/*
 * Bus state only bus memory v8 reaches (ruling H3): a CPU request parked behind a list request,
 * which is the certified retry of a LOCK_WAIT reply, and an acquired draw surface.
 */
static bool contract_8_only(const Cpu *cpu)
{
    if (list_bus_occupied(cpu) && cpu->bus.command != CONS32_BUS_IDLE) {
        return true;
    }
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        if (cpu->list.channels[i].draw_surface != 0) {
            return true;
        }
    }
    return false;
}

/*
 * cpu holds the v7 words already. Checks the eight words and, under contract 9, ruling H3, then
 * sets the contract, the age and the list engine's selection, which follows the contract on
 * every machine cons32_machine_state_valid accepts.
 */
bool snapshot_contract_load(Cpu *cpu, const uint64_t *words)
{
    uint64_t contract = words[SW_BUS_CONTRACT];
    uint64_t age = words[SW_REFRESH_AGE];
    for (uint32_t i = SW_REFRESH_AGE + 1; i < SW_V8_END; i++) {
        if (words[i] != 0) {
            return false;
        }
    }
    if ((contract != 8 && contract != 9) || age >= (contract == 9 ? REFRESH_AGE_END : 1)) {
        return false;
    }
    if (contract == 9 && contract_8_only(cpu)) {
        return false;
    }
    cpu->bus_contract_9 = contract == 9;
    cpu->refresh_age = (uint32_t)age;
    cpu->list.graphics_v2 = contract == 9;
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
