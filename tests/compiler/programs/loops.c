/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x13BA
// while, for and do each sum 1..100 (5050); if checks they agree.
int main(void)
{
    int i = 1;
    int s1 = 0;
    int s2 = 0;
    int s3 = 0;

    while (i <= 100) {
        s1 += i;
        i++;
    }
    for (i = 1; i <= 100; i++) {
        s2 = s2 + i;
    }
    i = 100;
    do {
        s3 += i;
    } while (--i);
    if (s1 == s2 && s2 == s3) {
        return s1;
    } else {
        return 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
