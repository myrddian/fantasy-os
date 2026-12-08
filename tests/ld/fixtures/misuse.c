/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xFFFFFFFF
// screen: abort
// A second free is misuse of the C library's heap, which calls abort: it prints abort and ends
// the task with -1 (tests/ld/libc.sh).
#include <stdlib.h>

int main(void)
{
    char *p = malloc(16);

    free(p);
    free(p);
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
