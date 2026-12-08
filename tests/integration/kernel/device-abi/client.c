/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <stddef.h>

int main(void)
{
    uint32_t input[] = {0x01fe8055u, 2};
    const uint8_t *bytes = (const uint8_t *)input + 1;
    uint32_t words[] = {0xdeadbeefu, 0x11223344u, 0x12345678u};

    if (sizeof(Cons32DeviceStatus) != 4) {
        return 1;
    }
    if (abi_probe(bytes, 4, -65537, 0x10000011u, &words[1]) != CONS32_DEVICE_OK ||
        words[1] != 0xeffefe6fu) {
        return 2;
    }

    uint32_t *misaligned = (uint32_t *)((uintptr_t)&words[1] + 1u);
    if (abi_probe(bytes, 17, 0, 0, &words[1]) != CONS32_DEVICE_INVALID ||
        abi_probe(NULL, 1, 0, 0, &words[1]) != CONS32_DEVICE_INVALID ||
        abi_probe(bytes, 1, 0, 0, NULL) != CONS32_DEVICE_INVALID ||
        abi_probe(bytes, 1, 0, 0, misaligned) != CONS32_DEVICE_INVALID) {
        return 3;
    }
    if (abi_probe(NULL, 0, 0, 0, &words[1]) != CONS32_DEVICE_PENDING ||
        words[0] != 0xdeadbeefu || words[1] != 0xeffefe6fu || words[2] != 0x12345678u) {
        return 4;
    }
    return 41;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
