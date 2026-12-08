/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7
// screen: exiting
// stacks: any
// exit halts with its status as TOS, from inside the call.
#include <cons32.h>
#include <stdlib.h>

int main(void)
{
    Print("exiting");
    exit(7);
    return 5;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
