/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x20
// A slot leaf takes its last use inside a nested expression with a three-argument call.
// Values made inside that expression can reuse the slot after its value has been pushed.
#include "check.h"

static int combine(int x, int y, int z)
{
    return x * 7 - y + z;
}

static int reuse(int a, int b, int c)
{
    int d = a * b;
    int e = b - c;
    int k = c ^ a;
    int r = d - (e - combine(k, k + 1, (d * 2 + e) - (k - (a + 4))));
    int z = r - (a * 5 + (b - (c + r)));

    return r + z + e;
}

int main(void)
{
    check((unsigned)reuse(2, 3, 4), 149);
    check((unsigned)reuse(4, 2, 8), 253);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
