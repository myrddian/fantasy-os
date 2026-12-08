/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7D80
// classify: 1 -> 1 + 10 = 11, 2 -> 10, 5 -> 100 + 1000 + 10000 = 11100,
// 6 -> default 1000 + 10000 = 11000, 7 -> 10000, -3 -> 7. Sum 32128 = 0x7D80.
int classify(int x)
{
    int r = 0;

    switch (x) {
    case 1:
        r += 1;
    case 2:
        r += 10;
        break;
    case 5:
        r += 100;
    default:
        r += 1000;
    case 7:
        r += 10000;
        break;
    case -3:
        r = 7;
    }
    return r;
}

int main(void)
{
    return classify(1) + classify(2) + classify(5) + classify(6) + classify(7) + classify(-3);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
