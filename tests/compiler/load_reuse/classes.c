/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Storage-class and source-tag shapes (docs/adr/0035-value-model.md), checked by
// run_load_reuse.sh with the directives load_reuse/shapes.c describes. A store ends only the
// values it may overlap, and tagged objects are read at every mention.
// loads: other_global 1 3
// loads: other_member 1 3
// loads: same_member 2 2
// loads: other_array 1 3
// loads: same_array 2 2
// loads: byte_overlap 2 2
// loads: shared_reads 3 3
// loads: shared_between 3 3
// loads: shared_pointer 2 2
// loads: shared_member 3 4
// loads: device_reads 2 2
// seq: device_order LIT 0xF0000014 | LOAD | LIT 0xF0000010 | LOAD
// loads: device_writes 1 1
// seq: device_writes LIT 1 | LIT 0xF0000010 | STORE | LIT 1 | LIT 0xF0000010 | STORE

int g;
int h;
int table[8];
unsigned word;
__shared int sh;

struct Pair {
    int a;
    int b;
} pr;

struct Flags {
    __shared int ready;
    int count;
} fl;

#define REG_A (*(__device unsigned *)0xF0000010u)
#define REG_B (*(__device unsigned *)0xF0000014u)

/* A store to another global leaves g's value valid. */
int other_global(void)
{
    int a = g;

    h = 1;
    return a + g * g;
}

/* A store to another member of the same object does not overlap pr.a. */
int other_member(void)
{
    int x = pr.a;

    pr.b = 2;
    return x + pr.a * pr.a;
}

/* A store to pr.a itself ends its value. */
int same_member(void)
{
    int x = pr.a;

    pr.a = 2;
    return x + pr.a;
}

/* A store into table, at any index, stays inside table. */
int other_array(int i)
{
    int x = g;

    table[i] = 1;
    return x + g * g;
}

/* A store at an unknown index of table may overlap table[0]. */
int same_array(int i)
{
    int x = table[0];

    table[i] = 1;
    return x + table[0];
}

/* A byte store inside a word ends the word's value. */
unsigned byte_overlap(void)
{
    unsigned w = word;

    ((unsigned char *)&word)[1] = 0;
    return w + word;
}

/* __shared objects are read at every mention. */
int shared_reads(void)
{
    return sh + sh * sh;
}

/* A __shared read between two plain reads ends the reuse, as a volatile one does. */
int shared_between(void)
{
    int a = h;
    int d = sh;

    return a + d + h;
}

/* A pointer to __shared data reads it at each use. */
int shared_pointer(__shared int *p)
{
    return *p + *p;
}

/* A __shared member is read each time; the untagged member after the last fresh read is reused. */
int shared_member(void)
{
    return fl.ready + fl.ready + fl.count + fl.count;
}

/* __device registers are read at every mention. */
unsigned device_reads(void)
{
    return REG_A + REG_A;
}

/* Device reads stay in source order. */
unsigned device_order(void)
{
    unsigned a = REG_B;

    return REG_A - a;
}

/* Device writes are never merged or dropped, even when they store the same value. */
void device_writes(void)
{
    REG_A = 1;
    REG_A = 1;
    REG_B = REG_A;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
