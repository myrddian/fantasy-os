/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ls's size text and number helpers, included by ls.HC. A size is "-" for a directory, a plain
// number of bytes below 1024, and otherwise a number of K or M with one decimal below 10 and none
// from 10 up, both rounded down.
#define LS_SIZE_TEXT 8 // up to 6 bytes ("4095M") and the NUL, with room to spare

// Writes v in decimal at out with a NUL after it. Returns its digit count.
static U32 LsDigits(U32 v, U8 *out)
{
    U8 reversed[12];
    U32 count = 0;
    U32 i;

    do {
        reversed[count++] = '0' + v % 10;
        v /= 10;
    } while (v != 0);
    for (i = 0; i < count; i++) {
        out[i] = reversed[count - 1 - i];
    }
    out[count] = 0;
    return count;
}

// Writes the size of an entry at out, at most 6 bytes and a NUL.
static U0 LsSizeText(U32 size, Bool is_dir, U8 *out)
{
    U8 unit = 'K';
    U32 v = size; // in 1/1024 of the unit: bytes for K, K for M
    U32 shift = 10;
    U32 length;

    if (is_dir) {
        out[0] = '-';
        out[1] = 0;
        return;
    }
    if (size < 1024) {
        LsDigits(size, out);
        return;
    }
    if (size >> 10 >= 1024) {
        unit = 'M';
        v = size >> 10;
        shift = 20;
    }
    length = LsDigits(v >> 10, out);
    if (v >> 10 < 10) {
        out[length++] = '.';
        out[length++] = '0' + ((size & ((1u << shift) - 1)) * 10 >> shift);
    }
    out[length++] = unit;
    out[length] = 0;
}

// Prints count spaces.
static U0 LsPad(I32 count)
{
    while (count-- > 0) {
        " ";
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
