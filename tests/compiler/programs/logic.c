/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x145D
// t() counts its calls. Taken branches add 4 and 16; (0 || 5) adds 32, (7 && 0) adds 0;
// r = 52. Calls: 1 + 2 + 2 + 2 + 1 + 2 + 2 + 1 = 13, x = 0. 52 * 100 + 13 = 5213.
int count;

int t(int v)
{
    count++;
    return v;
}

int main(void)
{
    int r = 0;
    int x;

    if (t(0) && t(1)) {
        r += 1;
    }
    if (t(1) && t(0)) {
        r += 2;
    }
    if (t(1) && t(2)) {
        r += 4;
    }
    if (t(0) || t(0)) {
        r += 8;
    }
    if (t(3) || t(0)) {
        r += 16;
    }
    r += (t(0) || t(5)) * 32;
    r += (t(7) && t(0)) * 64;
    x = t(0) && t(9);
    return r * 100 + count + x;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
