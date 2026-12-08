/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xFC7
// apply(add, 3, 4) = 7, apply(mul, 7, 6) = 42, apply(sub, 42, 2) = 40.
// ops[i](10, i) for i = 0..2: add 10, sub 9, mul 20, sum 39. 40 * 100 + 39 = 4039.
typedef int (*binop)(int, int);

static int add(int a, int b) { return a + b; }
static int sub(int a, int b) { return a - b; }
static int mul(int a, int b) { return a * b; }

static binop ops[3] = { add, sub, mul };

struct holder {
    int bias;
    binop f;
};

static int apply(binop f, int x, int y)
{
    return f(x, y);
}

int main(void)
{
    struct holder h = { 0, sub };
    int r = apply(add, 3, 4);
    int s = 0;
    int i;

    r = apply(mul, r, 6);
    r = apply(h.f, r, 2);
    for (i = 0; i < 3; i++) {
        s += ops[i](10, i);
    }
    return r * 100 + (*ops[0])(s, h.bias);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
