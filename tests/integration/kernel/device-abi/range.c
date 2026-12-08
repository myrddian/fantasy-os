/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "range.h"

#include <stddef.h>

Cons32DeviceStatus abi_probe_range(const uint8_t *bytes, uint32_t length, const uint32_t *output)
{
    if (output == NULL || ((uintptr_t)output & 3u) != 0 || length > 16 ||
        (length != 0 && bytes == NULL)) {
        return CONS32_DEVICE_INVALID;
    }
    return length == 0 ? CONS32_DEVICE_PENDING : CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
