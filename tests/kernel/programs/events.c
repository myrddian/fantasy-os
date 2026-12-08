/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stdint.h>

#include "cons32.h"

/* EVENTS, for the shell's input tests: it reads two events with GetEvent, then one character
 * with GetChar, which skips any key event before it, and prints the three words in hex. All
 * three come from the one queue of the foreground task, in the order they arrived. */

int main(void)
{
    int32_t first = GetEvent();
    int32_t second = GetEvent();
    int32_t c = GetChar();

    cons32_print("EVENTS %08x %08x %08x\n", first, second, c);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
