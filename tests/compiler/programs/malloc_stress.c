/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0
// 1,000 allocations of 8 + (i * 37) % 200 bytes, each filled with its own byte (i & 0xFF) and
// aligned to 8. Every block with i % 3 == 1 is freed, then 300 more blocks (size 4 + (j * 53) % 120,
// fill 0xA0 + j % 16) are allocated into the holes and the top, and every j % 5 == 2 of those is
// freed. Every block still live must hold exactly its fill: an overlap or a header write into a
// payload shows up as a wrong byte. After everything is freed the heap is whole again, so the
// first malloc returns the first block's address. A failure returns its stage: 1 allocation fails
// or is misaligned, 2 contents of the first set, 3 of the second set, 4 coalescing.
#include <stdlib.h>
#include <string.h>

#define FIRST 1000
#define SECOND 300

static unsigned char *first[FIRST];
static unsigned char *second[SECOND];

static unsigned first_size(int i)
{
    return 8u + (unsigned)(i * 37) % 200u;
}

static unsigned second_size(int j)
{
    return 4u + (unsigned)(j * 53) % 120u;
}

static int holds(const unsigned char *p, unsigned size, unsigned char fill)
{
    unsigned k;

    for (k = 0; k < size; k++) {
        if (p[k] != fill) {
            return 0;
        }
    }
    return 1;
}

static int allocate_all(void)
{
    int i;

    for (i = 0; i < FIRST; i++) {
        first[i] = malloc(first_size(i));
        if (first[i] == 0 || ((unsigned)first[i] & 7u) != 0) {
            return 1;
        }
        memset(first[i], i & 0xFF, first_size(i));
    }
    for (i = 0; i < FIRST; i++) {
        if (i % 3 == 1) {
            free(first[i]);
            first[i] = 0;
        }
    }
    for (i = 0; i < SECOND; i++) {
        second[i] = malloc(second_size(i));
        if (second[i] == 0 || ((unsigned)second[i] & 7u) != 0) {
            return 1;
        }
        memset(second[i], 0xA0 + i % 16, second_size(i));
    }
    for (i = 0; i < SECOND; i++) {
        if (i % 5 == 2) {
            free(second[i]);
            second[i] = 0;
        }
    }
    return 0;
}

static int check_live(void)
{
    int i;

    for (i = 0; i < FIRST; i++) {
        if (first[i] != 0 && !holds(first[i], first_size(i), (unsigned char)(i & 0xFF))) {
            return 2;
        }
    }
    for (i = 0; i < SECOND; i++) {
        if (second[i] != 0 && !holds(second[i], second_size(i), (unsigned char)(0xA0 + i % 16))) {
            return 3;
        }
    }
    return 0;
}

int main(void)
{
    unsigned char *base;
    unsigned char *where;
    int r;
    int i;

    base = malloc(1);
    if (base == 0) {
        return 1;
    }
    free(base);
    r = allocate_all();
    if (r == 0) {
        r = check_live();
    }
    if (r != 0) {
        return r;
    }
    where = first[0];
    for (i = 0; i < FIRST; i++) {
        free(first[i]); /* free(NULL) is allowed */
    }
    for (i = 0; i < SECOND; i++) {
        free(second[i]);
    }
    base = malloc(1);
    return base == where ? 0 : 4;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
