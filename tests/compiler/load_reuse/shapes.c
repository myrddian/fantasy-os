/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Value model shapes (docs/adr/0035-value-model.md), checked by run_load_reuse.sh. Each
//   // loads: FUNCTION WITH WITHOUT
// line gives the number of load instructions in FUNCTION's -S code by default and with
// --no-load-reuse. Each
//   // seq: FUNCTION A | B | ...
// line names consecutive lines of FUNCTION's default code.
// loads: in_block 1 3
// seq: in_block LOAD | DUP | PUT 2 | OVER | MUL
// loads: across_branch 1 4
// loads: once_past_branch 2 2
// loads: lost_opening 3 3
// loads: across_store 2 2
// loads: across_call 2 2
// loads: through_pointer 2 2
// loads: same_pointer 1 3
// loads: local_address 3 3
// loads: volatile_reads 3 3
// loads: volatile_between 3 3
// loads: after_join 2 2
// loads: loop_head 1 1
// loads: element_twice 1 2
// loads: deep_fallback 63 63
// loads: field_chain 2 4
// seq: element_address SHL | ADD | DUP | PUT 2

int g;
int h;
int table[8];
volatile int device_word;

struct Node {
    struct Node *next;
    int value;
};

void touch(void)
{
    g++;
}

int sink63(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9,
           int b0, int b1, int b2, int b3, int b4, int b5, int b6, int b7, int b8, int b9,
           int c0, int c1, int c2, int c3, int c4, int c5, int c6, int c7, int c8, int c9,
           int d0, int d1, int d2, int d3, int d4, int d5, int d6, int d7, int d8, int d9,
           int e0, int e1, int e2, int e3, int e4, int e5, int e6, int e7, int e8, int e9,
           int f0, int f1, int f2, int f3, int f4, int f5, int f6, int f7, int f8, int f9, int last,
           int more, int extra)
{
    return a0 + f9 + last;
}

/* A global read three times in one expression is loaded once. */
int in_block(void)
{
    return g * g + g;
}

/* The fall-through of a branch still has the value. A use there counts half (value_guides.c), so
 * it takes three to pay for holding it. */
int across_branch(int k)
{
    if (g != k) {
        return g * g + g;
    }
    return 0;
}

/* One use past a branch saves less than holding g costs, so g is loaded again. */
int once_past_branch(int k)
{
    if (g != k) {
        return g + 1;
    }
    return 0;
}

/* Holding g from the first statement would stop the stack-locals pass opening a and b with their
 * own stores, which costs more than the one use saves. */
int lost_opening(void)
{
    int a = g;
    int b = h;

    return a + b + g;
}

/* A store through a pointer may write g. */
int across_store(int *p)
{
    int a = g;

    *p = 1;
    return a + g;
}

/* A callee may write g. */
int across_call(void)
{
    int a = g;

    touch();
    return a + g;
}

/* *q is read again after a store through p, which may alias it. */
int through_pointer(int *p, int *q)
{
    int a = *q;

    *p = 5;
    return a + *q;
}

/* Two reads of *p with nothing between them. */
int same_pointer(int *p)
{
    return *p * *p + *p;
}

/* A local whose address escapes is memory too: the call may change it. */
int local_address(void)
{
    int x[2];
    int *p = x;

    x[0] = g;
    touch();
    return p[0] + x[0];
}

/* Volatile objects are read at every mention. */
int volatile_reads(void)
{
    return device_word + device_word * device_word;
}

/* A volatile read between two plain reads ends the reuse. */
int volatile_between(void)
{
    int a = h;
    int d = device_word;

    return a + d + h;
}

/* At a join the value is not available on every path, so it is loaded again. */
int after_join(int k)
{
    int a = 0;

    if (k) {
        a = g;
    }
    return a + g;
}

/* No value is carried around a loop: the read at its head runs every iteration. */
int loop_head(void)
{
    int n = 0;

    while (g != 0) {
        n++;
    }
    return n;
}

/* An element read twice in the same region. */
int element_twice(int i)
{
    return table[i] * table[i];
}

/* The computed address of table[i] is kept for the store as well. */
void element_address(int i, int v)
{
    table[i] = table[i] + v;
}

/* p->next->value twice: both loads of the chain are reused. */
int field_chain(struct Node *p)
{
    return p->next->value * 2 + p->next->value;
}

/* 63 arguments leave no slot within the near depth, so every load stays. */
int deep_fallback(void)
{
    return sink63(g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g,
                  g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g,
                  g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g, g);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
