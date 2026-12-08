/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x59B
// g 5; arr {1, 2, 0, 4} sums to 7 (12); str[0] 'a' 97 + str[3] 0 + sizeof 4 (113);
// ps[4] 'o' 111 (224); *pa 4 (228); counter 0; p.c 65 + p.s -2 + p.i 1000 (1291);
// sh {-1, 2, 0} sums to 1 (1292); next() twice 10 + 11 (1313); counter after ++ 1 (1314);
// *pe 'y' 121 (1435 = 0x59B).
int g = 5;
int arr[4] = { 1, 2, [3] = 4 };
char str[] = "abc";
char *ps = "hello";
int *pa = &arr[3];
static int counter;
struct pt {
    char c;
    short s;
    int i;
} p = { 'A', -2, 1000 };
short sh[3] = { -1, 2 };
const char *pe = "xyz" + 1;

int next(void)
{
    static int n = 10;

    return n++;
}

int main(void)
{
    int r = 0;

    r += g;
    r += arr[0] + arr[1] + arr[2] + arr[3];
    r += str[0] + str[3] + (int)sizeof str;
    r += ps[4];
    r += *pa;
    r += counter;
    r += p.c + p.s + p.i;
    r += sh[0] + sh[1] + sh[2];
    r += next();
    r += next();
    counter++;
    r += counter;
    r += *pe;
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
