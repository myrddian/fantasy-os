/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x54DAFD01
// The address of automatic objects: &local and &parameter passed to callees, local arrays,
// arrays of arrays and structs, pointer arithmetic, differences and comparisons (C99 6.5.6,
// 6.5.8, 6.5.9). Expected values are derived by hand beside each check. Sizes are this
// target's: short 2, int and pointers 4, struct S {char; int; short} 12 with its int at 4.
// There are 49 checks, all matching: (31^49 - 1) / 30 mod 2^32 = 0x54DAFD01 (check.h).
#include "check.h"

#include <stddef.h>

struct S {
    char c;
    int i;
    short h;
};

struct Node {
    int v;
    struct Node *next;
};

static int id(int x)
{
    return x;
}

static void set(int *p, int v)
{
    *p = v;
}

static void swap(int *a, int *b)
{
    int t = *a;

    *a = *b;
    *b = t;
}

static void set_char(char *p)
{
    *p = (char)id(0x1FF);
}

static void fill_s(struct S *s)
{
    s->c = 'A';
    s->i = -5;
    s->h = (short)id(40000);
}

static int sum(const int *a, int n)
{
    int h = 0;
    int k;

    for (k = 0; k < n; k++) {
        h = h * 10 + a[k];
    }
    return h;
}

/* The parameter's own slot is an lvalue whose address may be taken. */
static int bump_param(int a)
{
    int *p = &a;

    *p += 1;
    return a;
}

static char bump_char_param(char c)
{
    char *p = &c;

    *p = (char)(*p + 1);
    return c;
}

/* Digits in list order: h = h * 10 + v. */
static int walk(const struct Node *n)
{
    int h = 0;

    for (; n != NULL; n = n->next) {
        h = h * 10 + n->v;
    }
    return h;
}

/* Each level links its own frame's node to the caller's, so the list lives across frames. */
static int chain(int n, struct Node *prev, unsigned outer)
{
    struct Node me;

    me.v = n;
    me.next = prev;
    if (prev != NULL && (unsigned)&me >= outer) {
        return -1; /* frames grow down: an inner local lies below its caller's */
    }
    if (n == 0) {
        return walk(&me);
    }
    return chain(n - 1, &me, (unsigned)&me);
}

static void scalars(void)
{
    int x = 1;
    int y = 2;
    char c = 0;

    set(&x, 5);
    check(x, 5);
    swap(&x, &y);
    check(x, 2);
    check(y, 5);
    set_char(&c);
    check(c, -1);
    check(bump_param(41), 42);
    check(bump_char_param(127), -128);
    check(&x != &y, 1);
    check(&x == &x, 1);
    check(chain(4, NULL, 0), 1234); /* the nodes 0 -> 1 -> 2 -> 3 -> 4 */
}

static void short_array(void)
{
    short sa[5];
    short *p = sa;
    int k;

    for (k = 0; k < 5; k++) {
        *p++ = (short)(k * 1000 - 2000);
    }
    check(sa[0], -2000);
    check(sa[4], 2000);
    check(p == sa + 5, 1);
    check(&sa[4] - &sa[1], 3);
    check((char *)&sa[4] - (char *)&sa[1], 6);
    check(&sa[0] - &sa[3], -3);
    check(sa + 1 < sa + 3, 1);
    check(sa + 3 <= sa + 3, 1);
    check(sa + 3 > sa + 4, 0);
    check(sa + 4 >= sa + 2, 1);
    p = &sa[3];
    check(p[-2], -1000);
    check(*(p - 3), -2000);
    check(sizeof sa, 10);
}

static void int_array(void)
{
    int arr[4] = {1, 2, 3, 4};
    int *pp = arr;
    int **ppp = &pp;

    (*ppp)[2] = 9;
    *ppp += 1;
    check(*pp, 2);
    check(pp[1], 9);
    **ppp = 7;
    check(sum(arr, 4), 1794);
    check(sum(&arr[1], 2), 79);
    check((unsigned)&arr[3] - (unsigned)&arr[0], 12);
    check(arr == &arr[0], 1);
}

static void matrix(void)
{
    int m[3][4];
    int (*row)[4];
    int i;
    int j;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++) {
            m[i][j] = i * 4 + j;
        }
    }
    row = m + 1;
    check(row[1][2], 10);
    check(*(*(m + 2) + 3), 11);
    check((*row)[3], 7);
    check(&m[2][0] - &m[0][0], 8);
    check(sizeof m, 48);
    check(sizeof m[0], 16);
    check((char *)(row + 1) - (char *)row, 16);
    check(sum(m[2], 3), 900); /* 8, 9, 10: (8 * 10 + 9) * 10 + 10 */
}

static void local_struct(void)
{
    struct S s;
    struct S *sp = &s;
    short *hp = &s.h;

    fill_s(&s);
    check(s.c, 65);
    check(s.i, -5);
    check(s.h, -25536); /* 40000 - 65536 */
    check((char *)&s.i - (char *)&s, 4);
    check((char *)&s.h - (char *)&s, 8);
    check(offsetof(struct S, h), 8);
    check(sizeof s, 12);
    *hp = 7;
    check(sp->h, 7);
    check(&sp->i == &s.i, 1);
}

static void null_pointer(void)
{
    int *np = 0;
    int x = 3;

    check(np == NULL, 1);
    check(!np, 1);
    np = &x;
    check(np != NULL, 1);
    check(*np, 3);
}

int main(void)
{
    scalars();
    short_array();
    int_array();
    matrix();
    local_struct();
    null_pointer();
    return (int)check_result();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
