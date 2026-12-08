/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// cc: -nostart
// expect: 0x5747
// -nostart (spec/abi/c-calling-v1.md#startup) leaves compiler/runtime/start.c out, so the
// program supplies _start, which the code at address 0 calls, and may define abort, exit and
// abs itself. The rest of the runtime is still linked: strlen comes from string.c.
// Nothing clears BSS here, but the loader cleared RAM, so `counter` starts at 0.
#include <string.h>

static int counter;

int abs(int x)
{
    return x < 0 ? -x : x;
}

int _start(void)
{
    counter += abs(-0x5740);
    return counter + (int)strlen("seven..");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
