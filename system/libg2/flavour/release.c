/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../internal.h"

/* The release build, build/libg2.o (spec/abi/libg2-v1.md#release-and-debug-builds, owner decision
 * 2026-12-12): the library trusts the program's commands and the device refuses what it cannot
 * run. Only build/libg2.o and build/libg2-core.o link this file; debug.c is the other build. */

const bool g2_debug = false;

/* Never called while g2_debug is false. */
Cons32DeviceStatus g2_cmd_check(const Cons32G2Cmd *cmd)
{
    (void)cmd;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
