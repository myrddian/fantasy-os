/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x7356F180
#include "check.h"

/* The value model (docs/adr/0035-value-model.md): a value loaded or an address computed again in
 * a straight line is kept on the stack, and every store that may overlap it, every call, every
 * volatile, __shared or __device access and every join ends that. Each function here computes a
 * value the reuse must not change; the wanted values come from host cc, with the tags defined
 * away, and match a --no-load-reuse build. */

typedef struct Node {
    struct Node *next;
    int value;
    unsigned char tag;
    short half;
} Node;

static int g;
static int h;
static int table[8];
static unsigned word;
static volatile int counter;
static int w0, w1, w2, w3, w4, w5, w6, w7, w8, w9, w10, w11, w12, w13;
static Node nodes[3];
static struct {
    int a;
    int b;
} pair;
static __shared int beat;

static void bump_g(void)
{
    g += 10;
}

static int twice_sum(void)
{
    return g * g + g;
}

/* A store through a pointer to g changes what the second read sees. */
static int store_alias(int *p)
{
    int a = g;

    *p = 7;
    return a * 100 + g;
}

static int call_between(void)
{
    int a = g;

    bump_g();
    return a * 1000 + g;
}

/* x's address escapes, so a store through p is seen by the next read of x. */
static int local_alias(void)
{
    int x[1];
    int *p = x;
    int a;

    x[0] = 4;
    a = x[0];
    *p = 9;
    return a * 10 + x[0];
}

/* A byte store into a word changes the word's next load. */
static unsigned byte_alias(void)
{
    unsigned a = word;

    ((unsigned char *)&word)[0] = 0xFFu;
    return a + word;
}

static int volatile_reads(void)
{
    int a;

    counter = 3;
    a = counter + counter;
    counter = counter + 1;
    return a * 10 + counter;
}

static int joins(int k)
{
    int a = g;

    if (k > 2) {
        g = k;
    }
    return a + g * 2;
}

static int loop_sum(int n)
{
    int i;
    int s = 0;

    for (i = 0; i < n; i++) {
        table[i & 7] = table[i & 7] + i;
        s += table[i & 7] * 3 + table[(i + 1) & 7];
    }
    return s;
}

static int chain(Node *p)
{
    int a = p->next->value + p->next->value * 2;

    p->next->value = a;
    return a + p->next->value + p->next->tag + p->next->half;
}

/* More reused values than the stack-locals pass keeps: the rest are loaded again. */
static int many(void)
{
    return w0 * w0 + w1 * w1 + w2 * w2 + w3 * w3 + w4 * w4 + w5 * w5 + w6 * w6 + w7 * w7 +
           w8 * w8 + w9 * w9 + w10 * w10 + w11 * w11 + w12 * w12 + w13 * w13;
}

/* A dense switch's table dispatch next to reused loads. */
static int dispatch(int k)
{
    switch (h + k) {
    case 0: return h + 1;
    case 1: return h * 2;
    case 2: return h - 3;
    case 3: return h ^ 5;
    case 4: return h + h;
    default: return -h;
    }
}

/* A store to the other member keeps pair.a; a store through p may not. */
static int members(int *p)
{
    int x = pair.a;

    pair.b = 5;
    x = x * 10 + pair.a;
    *p = 9;
    return x * 10 + pair.a;
}

/* Frame stores end only the words they overlap, and a store through p ends them all. */
static int frame_parts(void)
{
    int x[2];
    int *p = x;
    int a;

    x[0] = 1;
    x[1] = 2;
    a = x[1];
    x[0] = 7;
    a = a * 10 + x[1] + x[0];
    p[1] = 4;
    return a * 10 + x[1];
}

static int shared_beat(void)
{
    beat = 2;
    return beat * beat + beat;
}

static int fib(int n)
{
    return n < 2 ? n + g - g : fib(n - 1) + fib(n - 2);
}

int main(void)
{
    int i;

    g = 3;
    check((unsigned)twice_sum(), 12u);
    check((unsigned)store_alias(&g), 307u);
    check((unsigned)store_alias(&h), 707u);
    check((unsigned)call_between(), 7017u);
    check((unsigned)local_alias(), 49u);
    word = 0x100u;
    check(byte_alias(), 0x2FFu);
    check((unsigned)volatile_reads(), 64u);
    g = 1;
    check((unsigned)joins(1), 3u);
    check((unsigned)joins(5), 11u);
    check((unsigned)loop_sum(20), 874u);
    nodes[0].next = &nodes[1];
    nodes[1].value = 5;
    nodes[1].tag = 2;
    nodes[1].half = -1;
    check((unsigned)chain(&nodes[0]), 31u);
    w0 = 1, w1 = 2, w2 = 3, w3 = 4, w4 = 5, w5 = 6, w6 = 7;
    w7 = 8, w8 = 9, w9 = 10, w10 = 11, w11 = 12, w12 = 13, w13 = 14;
    check((unsigned)many(), 1015u);
    h = 2;
    for (i = 0; i < 7; i++) {
        check((unsigned)dispatch(i - 2), (unsigned)(i == 0 ? 3 : i == 1 ? 4 : i == 2 ? -1 : i == 3 ? 7 : i == 4 ? 4 : -2));
    }
    pair.a = 1;
    check((unsigned)members(&pair.a), 119u);
    pair.a = 1;
    check((unsigned)members(&pair.b), 111u);
    check((unsigned)frame_parts(), 294u);
    check((unsigned)shared_beat(), 6u);
    check((unsigned)fib(12), 144u);
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
