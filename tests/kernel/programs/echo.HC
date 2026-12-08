/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ECHO, for the shell's input tests: it sleeps a second first, so a test can type while it is the
// foreground task but not yet reading, then reads one line with GetChar up to a newline. It prints
// how many characters came and the first 32 of them, and exits with the count.
#include <kernel.h>

#define KEPT 32

I32 main()
{
    U8 line[KEPT + 1];
    I32 count = 0;
    I32 c;

    TaskSleep(1000);
    while ((c = GetChar) != '\n') {
        if (count < KEPT) {
            line[count] = c;
        }
        count++;
    }
    line[count < KEPT ? count : KEPT] = 0;
    "ECHO got %d: %s\n", count, line;
    return count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
