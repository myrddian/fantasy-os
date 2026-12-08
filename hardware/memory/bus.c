/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32.h"

uint64_t cons32_memory_cycle(uint8_t *ram, const uint8_t *rom, uint32_t ram_bytes, uint32_t command,
                             uint32_t address, uint32_t data, uint32_t lanes, uint32_t waited)
{
    if (command == CONS32_BUS_IDLE) {
        return 0;
    }

    const uint8_t *source;
    uint32_t offset;
    uint32_t wait_edges;
    if ((address & 3u) || lanes == 0 || lanes > 15 ||
        (command != CONS32_BUS_READ && command != CONS32_BUS_WRITE)) {
        return CONS32_BUS_READY | CONS32_BUS_ERROR;
    }
    if (address < ram_bytes) {
        source = ram;
        offset = address;
        wait_edges = 1;
    } else if (address >= CONS32_ROM_BASE && command == CONS32_BUS_READ) {
        source = rom;
        offset = address - CONS32_ROM_BASE;
        wait_edges = 2;
    } else {
        return CONS32_BUS_READY | CONS32_BUS_ERROR;
    }
    if (waited < wait_edges) {
        return 0;
    }

    uint32_t value = 0;
    for (uint32_t lane = 0; lane < 4; lane++) {
        if (!(lanes & (1u << lane))) {
            continue;
        }
        uint32_t shift = 8 * lane;
        if (command == CONS32_BUS_WRITE) {
            ram[offset + lane] = (uint8_t)(data >> shift);
        } else {
            value |= (uint32_t)source[offset + lane] << shift;
        }
    }
    return CONS32_BUS_READY | value;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
