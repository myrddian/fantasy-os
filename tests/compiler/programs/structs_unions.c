/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x6167FC01
// Records (C99 6.5.2.3, 6.5.16.1, 6.7.2.1, 6.7.8): assignment and copy, pass and return by
// value, nested records, arrays of records, designated initializers and unions. The earlier
// structs.c covers the calling convention's record words; this one covers C semantics.
// Layouts on this target, by hand:
//   struct In {char tag; short val;}           tag 0, val 2, size 4, align 2
//   struct Out {int id; struct In in[2]; char name[3];}  id 0, in 4, name 12, size 16, align 4
//   struct T3 {char a, b, c;}                  size 3, align 1
//   union U {int i; short s[2]; char c[4]; struct In in;}  size 4
//   struct Tagged {char kind; union U u;}      u at 4, size 8
// Expected values are derived by hand beside each check.
// There are 65 checks, all matching: (31^65 - 1) / 30 mod 2^32 = 0x6167FC01 (check.h).
#include "check.h"

#include <stddef.h>

struct In {
    char tag;
    short val;
};

struct Out {
    int id;
    struct In in[2];
    char name[3];
};

struct T3 {
    char a, b, c;
};

union U {
    int i;
    short s[2];
    char c[4];
    struct In in;
};

struct Tagged {
    char kind;
    union U u;
};

static int id(int x)
{
    return x;
}

static struct Out make(int n)
{
    struct Out o;

    o.id = n;
    o.in[0].tag = (char)('a' + n);
    o.in[0].val = (short)(n * 100);
    o.in[1].tag = (char)('A' + n);
    o.in[1].val = (short)(-n);
    o.name[0] = 'x';
    o.name[1] = (char)('0' + n);
    o.name[2] = 0;
    return o;
}

/* Changes only its own copy. */
static int scramble(struct Out o)
{
    o.id = 99;
    o.in[1].val = 1234;
    return o.id + o.in[1].val;
}

static struct In swap_in(struct In x)
{
    struct In r;

    r.tag = (char)x.val;
    r.val = x.tag;
    return r;
}

static union U flip(union U u)
{
    short t = u.s[0];

    u.s[0] = u.s[1];
    u.s[1] = t;
    return u;
}

static void layout(void)
{
    check(sizeof(struct In), 4);
    check(offsetof(struct In, val), 2);
    check(sizeof(struct Out), 16);
    check(offsetof(struct Out, in), 4);
    check(offsetof(struct Out, in[1].val), 10);
    check(offsetof(struct Out, name), 12);
    check(sizeof(struct T3), 3);
    check(sizeof(union U), 4);
    check(sizeof(struct Tagged), 8);
    check(offsetof(struct Tagged, u), 4);
}

static void assign_and_copy(void)
{
    struct Out a = make(3);
    struct Out b;
    struct Out c;

    b = a;
    a.id = 7;
    a.in[1].val = 55;
    a.name[1] = 'q';
    check(b.id, 3);
    check(b.in[0].tag, 'd');
    check(b.in[0].val, 300);
    check(b.in[1].tag, 'D');
    check(b.in[1].val, -3);
    check(b.name[1], '3');
    check(a.in[1].val, 55);
    c = b = a;
    check(c.id, 7);
    check(b.name[1], 'q');
    check(scramble(c), 1333);
    check(c.id, 7);
    check(c.in[1].val, 55);
    check(make(2).in[1].val, -2);
    check(make(5).name[1], '5');
    check(swap_in(a.in[0]).tag, 44);  /* (char)300 = 300 - 256 */
    check(swap_in(a.in[0]).val, 'd');
    a.in[1] = swap_in(a.in[1]);
    check(a.in[1].tag, 55);
    check(a.in[1].val, 'D');
}

static void arrays_of_records(void)
{
    struct Out arr[3];
    struct Out *p;
    struct T3 t[3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};
    struct T3 u;
    int k;
    int h = 0;

    for (k = 0; k < 3; k++) {
        arr[k] = make(k + 1);
    }
    p = &arr[1];
    check(p->id, 2);
    check(p[1].in[0].val, 300);
    check((p - 1)->in[1].tag, 'B');
    check(sizeof arr, 48);
    check((char *)&arr[2] - (char *)arr, 32);
    check(sizeof t, 9);
    check((char *)&t[2] - (char *)t, 6);
    t[0] = t[2];
    u = t[1];
    t[1] = t[0];
    for (k = 0; k < 3; k++) {
        h = h * 31 + t[k].a * 100 + t[k].b * 10 + t[k].c;
    }
    check(h, 783477);  /* 789, 789, 789: (789 * 31 + 789) * 31 + 789 = 789 * 993 */
    check(u.a * 100 + u.b * 10 + u.c, 456);
}

static void initializers(void)
{
    struct Out o = {.id = 7, .in = {{'a', -3}, [1].val = 300}, .name = "xy"};
    struct Out z = {0};
    struct In ins[] = {[2] = {'z', 9}, [0].val = 1};

    check(o.id, 7);
    check(o.in[0].tag, 'a');
    check(o.in[0].val, -3);
    check(o.in[1].tag, 0);
    check(o.in[1].val, 300);
    check(o.name[1], 'y');
    check(o.name[2], 0);
    check(z.in[1].val + z.name[2] + z.id, 0);
    check(sizeof ins, 12);
    check(ins[0].tag, 0);
    check(ins[0].val, 1);
    check(ins[1].val, 0);
    check(ins[2].tag, 'z');
    check((struct In){'k', 2}.tag, 'k');
}

static void unions(void)
{
    union U u;
    union U v;
    struct Tagged t;

    u.i = id(0x12345678);
    check(u.s[0], 0x5678);
    check(u.s[1], 0x1234);
    check(u.c[0], 0x78);
    check(u.c[3], 0x12);
    check(u.in.tag, 0x78);
    check(u.in.val, 0x1234);
    v = u;
    u.c[0] = (char)id(0x9A);
    check(v.i, 0x12345678);
    check(u.i, 0x1234569A);
    check(u.in.tag, -102); /* 0x9A - 0x100 */
    v = flip(v);
    check(v.i, 0x56781234);
    check(u.i, 0x1234569A);
    t.kind = 2;
    t.u = flip(u);
    check(t.u.s[0], 0x1234);
    check(t.u.i, 0x569A1234);
    check(t.kind, 2);
}

int main(void)
{
    layout();
    assign_and_copy();
    arrays_of_records();
    initializers();
    unions();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
