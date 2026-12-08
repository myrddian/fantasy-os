/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x9A4E
// Records by value and as results (spec/abi/c-calling-v1.md).
// dot({3, 4}, {5, 6}) = 15 + 24 = 39. bump(cs[1]) = {11, 20, 32}, sum3 63: 39063.
// sum3(cs[1]) is still 60: 39123. make(7, 8).y 8: 39131. p = q gives {5, 6}, 56: 39187.
// mut(p) 100 + p.x 5: 39292. bigsum(fill(1)) = 1 + ... + 20 = 210: 39502 = 0x9A4E.
struct P {
    int x, y;
};

struct C {
    char a, b, c;
};

struct Big {
    int v[20];
};

struct P make(int x, int y)
{
    struct P p;

    p.x = x;
    p.y = y;
    return p;
}

int dot(struct P a, struct P b)
{
    return a.x * b.x + a.y * b.y;
}

struct C bump(struct C c)
{
    c.a++;
    c.c += 2;
    return c;
}

int sum3(struct C c)
{
    return c.a + c.b + c.c;
}

int mut(struct P a)
{
    a.x = 100;
    return a.x;
}

struct Big fill(int k)
{
    struct Big b;
    int i;

    for (i = 0; i < 20; i++) {
        b.v[i] = k + i;
    }
    return b;
}

int bigsum(struct Big b)
{
    int s = 0;
    int i;

    for (i = 0; i < 20; i++) {
        s += b.v[i];
    }
    return s;
}

int main(void)
{
    struct P p = make(3, 4), q;
    struct C cs[2] = { { 1, 2, 3 }, { 10, 20, 30 } };
    struct C d;
    int r;

    q = make(5, 6);
    r = dot(p, q);
    d = bump(cs[1]);
    r = r * 1000 + sum3(d);
    r += sum3(cs[1]);
    r += make(7, 8).y;
    p = q;
    r += p.x * 10 + p.y;
    r += mut(p) + p.x;
    r += bigsum(fill(1));
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
