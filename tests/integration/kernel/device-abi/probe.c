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
