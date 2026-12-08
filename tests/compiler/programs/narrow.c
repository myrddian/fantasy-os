/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x14421
// Values are weighted by position (k = 1..9), so a swapped signed and unsigned load shows.
// k1 c = 200 is -56: -56. k2 uc 200: 400. k3 s = 40000 is -25536: -76608. k4 us 40000: 160000.
// buf[i] = (char)(i * 40) is 0 40 80 120 -96 -56 -16 24, weighted by i + 1:
//   0 + 80 + 240 + 480 - 480 - 336 - 112 + 192 = 64.
// k6 uc 255 + 1 wraps to 0: 0. k7 c 127 + 1 wraps to -128: -896. k8 x 5 + 3 = 8: 64.
// k9 _Bool b = 7 is 1: 9. Sum 82977 = 0x14421.
int main(void)
{
    char c = (char)200;
    unsigned char uc = 200;
    short s = (short)40000;
    unsigned short us = 40000;
    int r = 0;
    char buf[8];
    char *p = buf;
    int i;
    int x = 5;
    int *px = &x;
    _Bool b = 7;

    r += 1 * c;
    r += 2 * uc;
    r += 3 * s;
    r += 4 * us;
    for (i = 0; i < 8; i++) {
        *p++ = (char)(i * 40);
    }
    for (i = 0; i < 8; i++) {
        r += (i + 1) * buf[i];
    }
    uc = 255;
    uc++;
    r += 6 * uc;
    c = 127;
    c++;
    r += 7 * c;
    *px += 3;
    r += 8 * x;
    r += 9 * b;
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
