/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0
// Allocator behaviour that the stress program cannot see. A failure returns its number.
//  1 first fit: with a hole of 64 below a guard, malloc(32) lands in the hole
//  2 coalescing: a, b, c freed in the order a, c, b become one block that holds 300 bytes at a
//  3 realloc keeps the contents when it moves, grows or shrinks, and realloc(p, 0) frees
//  4 calloc clears, and rejects a count * size that overflows
//  5 sizes the heap cannot hold return NULL, and 10 MiB succeeds once but not twice
//  6 after freeing the 10 MiB block it can be allocated again
#include <stdlib.h>
#include <string.h>

static int first_fit(void)
{
    char *x = malloc(64);
    char *g1 = malloc(16);
    char *y = malloc(16);
    char *z;

    free(x);
    z = malloc(32);
    if (z != x) {
        return 1;
    }
    free(z);
    free(y);
    free(g1);
    return 0;
}

static int coalescing(void)
{
    char *a = malloc(100);
    char *b = malloc(100);
    char *c = malloc(100);
    char *guard = malloc(8);
    char *d;

    free(a);
    free(c);
    free(b);
    d = malloc(300);
    if (d != a) {
        return 2;
    }
    free(d);
    free(guard);
    return 0;
}

static int resizing(void)
{
    char *p = malloc(10);
    int i;

    memcpy(p, "0123456789", 10);
    p = realloc(p, 1000);
    for (i = 0; i < 10; i++) {
        if (p == 0 || p[i] != '0' + i) {
            return 3;
        }
    }
    p = realloc(p, 4);
    if (p == 0 || memcmp(p, "0123", 4) != 0) {
        return 3;
    }
    if (realloc(p, 0) != 0 || realloc(0, 16) == 0) {
        return 3;
    }
    return 0;
}

static int clearing(void)
{
    unsigned *p;
    int i;

    p = malloc(40);
    memset(p, 0xFF, 40);
    free(p);
    p = calloc(10, 4);
    for (i = 0; i < 10; i++) {
        if (p == 0 || p[i] != 0) {
            return 4;
        }
    }
    free(p);
    return calloc(0x10000, 0x10001) != 0 ? 4 : 0;
}

static int limits(void)
{
    char *big;

    if (malloc(0x01000000u) != 0 || malloc(0xFFFFFFFFu) != 0 || malloc(0xFFFFFFF9u) != 0) {
        return 5;
    }
    big = malloc(10u * 1024u * 1024u);
    if (big == 0 || malloc(10u * 1024u * 1024u) != 0) {
        return 5;
    }
    big[0] = 1;
    big[10u * 1024u * 1024u - 1u] = 2;
    free(big);
    big = malloc(10u * 1024u * 1024u);
    return big == 0 ? 6 : 0;
}

int main(void)
{
    int r = first_fit();

    r = r != 0 ? r : coalescing();
    r = r != 0 ? r : resizing();
    r = r != 0 ? r : clearing();
    return r != 0 ? r : limits();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
