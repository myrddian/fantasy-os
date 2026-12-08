/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// trap: 4
// Unbounded recursion. Every call pushes a return address and every ENTER a frame on the
// return stack (spec/abi/c-calling-v1.md#frames); when the next push or frame would pass
// RS_LIMIT, CALL or ENTER traps with reason 4 (spec/isa/native-v2.md) instead of overwriting
// the memory below the return stack. The program must never halt.
static int depth;

static int down(int n)
{
    int pad[4];

    pad[0] = n;
    pad[3] = n * 2;
    depth++;
    return down(n + 1) + pad[0] + pad[3];
}

int main(void)
{
    return down(0);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
