/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* A board's RAM is whole MiB from 16 MiB to 256 MiB (spec/bus/memory-v5.md). */
bool ram_size_valid(uint32_t ram_bytes)
{
    return ram_bytes >= CONS32_RAM_BYTES && ram_bytes <= CONS32_RAM_MAX_BYTES &&
           ram_bytes % CONS32_RAM_UNIT_BYTES == 0;
}

/* RAM_SIZE at offset 0 is read-only. Every other offset of its page is reserved. */
uint64_t ram_size_register_access(const uint8_t *state, uint32_t offset, bool write)
{
    if (offset != 0) {
        return BUS_FAILURE;
    }
    if (write) {
        return BUS_REFUSAL(DIRECTION);
    }
    return CONS32_BUS_READY | reg_read(state, RAM_SIZE);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
