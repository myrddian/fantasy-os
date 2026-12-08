/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x174
// The loop adds 0 1 2 4 5 6 7 = 25 (skips 3, stops at 8). goto counts i to 5: 255.
// ?: picks 100: 355. The comma yields 7: 362. The compound literal's q[2] is 6: 368.
// The do loop runs until r % 4 == 0: 372 = 0x174.
int main(void)
{
    int r = 0;
    int i;
    int j;
    int *q;

    for (i = 0; i < 10; i++) {
        if (i == 3) {
            continue;
        }
        if (i == 8) {
            break;
        }
        r += i;
    }
    i = 0;
again:
    i++;
    if (i < 5) {
        goto again;
    }
    r = r * 10 + i;
    j = (i > 3) ? 100 : 200;
    r += j;
    r += (i, j, 7);
    q = (int[]){ 4, 5, 6 };
    r += q[2];
    do {
        r++;
    } while (r % 4);
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
