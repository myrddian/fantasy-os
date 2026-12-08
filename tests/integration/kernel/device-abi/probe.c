/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include "range.h"

Cons32DeviceStatus abi_probe(const uint8_t *bytes, uint32_t length, int32_t bias,
                             uint32_t seed, uint32_t *output)
{
    Cons32DeviceStatus status = abi_probe_range(bytes, length, output);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    uint32_t sum = 0;
    for (uint32_t i = 0; i < length; i++) {
        sum += bytes[i];
    }
    *output = seed ^ (uint32_t)bias ^ sum;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
