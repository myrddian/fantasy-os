/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xDEADBEEF
// screen: before abort
// stacks: any
// abort halts with TOS 0xDEADBEEF from inside the call, so the return stack is not unwound.
#include <cons32.h>
#include <stdlib.h>

int main(void)
{
    Print("before abort");
    abort();
    Print("never");
    return 5;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
