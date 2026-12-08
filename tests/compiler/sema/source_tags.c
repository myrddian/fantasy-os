/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* The source tags (spec/lang/c-builtins-v1.md#source-tags) are kinds of volatile: each may stand
 * wherever volatile may, they combine with it and with each other, and conversions between them
 * add or keep a qualifier, never drop one. */
__shared int ticks;
extern __shared int ticks;
extern volatile int ticks;
__shared volatile int both;
__shared __device int strict;
__shared int ring[4];
__shared int *to_shared;
int *__shared shared_pointer;
__device unsigned *const status = (__device unsigned *)0xF0000000u;

struct Queue {
    __shared int head;
    int tail;
};

__shared struct Queue whole;
struct Queue parts;

_Static_assert(sizeof(__shared int) == 4 && sizeof(__device short) == 2, "tags keep the size");
_Static_assert(sizeof whole == 8, "a tagged record keeps its layout");

int count(__shared const int *p, __device unsigned *reg)
{
    volatile int *v = &ticks;
    __shared int *s = v;
    __device int *d = s;
    __shared int *member = &whole.tail;
    __shared int *head = &parts.head;
    volatile int *element = &ring[2];

    to_shared = &ticks;
    return *p + (int)*reg + *d + *member + *head + *element + (int)*status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
