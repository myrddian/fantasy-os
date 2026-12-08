/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// cc: --isa=6
// expect: 0xD
// The default v6 image uses RAM up to DS_LIMIT (T - 2 MiB). On the default 16 MiB
// machine, 13 separate 1 MiB allocations fit. Both ends of each piece must be RAM.
#include <stdlib.h>

#if __CONS32_ISA__ != 6
#error "__CONS32_ISA__ is not 6 with --isa=6"
#endif

#define PIECE 0x00100000
#define PIECES 13

int main(void)
{
    int n;

    for (n = 0; n < PIECES; n++) {
        char *p = malloc(PIECE);

        if (p == NULL) {
            break;
        }
        p[0] = 1;
        p[PIECE - 1] = 1;
    }
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
