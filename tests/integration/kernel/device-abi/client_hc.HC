/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <stddef.h>

I32 main()
{
    U8 bytes[] = {0x80, 0xfe, 1, 2};
    U32 words[] = {0xdeadbeefu, 0x11223344u, 0x12345678u};

    Cons32DeviceStatus status = abi_probe(bytes, sizeof(bytes), -65537, 0x10000011u, &words[1]);
    if (status != CONS32_DEVICE_OK || words[1] != 0xeffefe6fu) {
        return 1;
    }
    status = abi_probe(bytes, 17, 0, 0, &words[1]);
    if (status != CONS32_DEVICE_INVALID || status >= 0) {
        return 2;
    }
    status = abi_probe(NULL, 0, 0, 0, &words[1]);
    if (status != CONS32_DEVICE_PENDING || status <= 0 ||
        words[0] != 0xdeadbeefu || words[1] != 0xeffefe6fu || words[2] != 0x12345678u) {
        return 3;
    }
    return 42;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
