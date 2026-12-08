/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Lifting shapes (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2), checked by
// run_ssa.sh: each `// ssa-has: FUNC TEXT` line needs TEXT in FUNC's --ssa-dump output.
// ssa-has: add2 = ADD v
// ssa-has: add2 = RET v
// ssa-not: add2 LDL
// ssa-has: choose params v
// ssa-has: choose = JZ B
// ssa-has: count = JMP B
// ssa-has: count depth 1
// ssa-has: twice = CALL add2, v
// ssa-has: first refused variadic
// ssa-has: handler refused interrupt
// ssa-has: pick = JMPI v
// ssa-has: pick preds B
// ssa-has: pick params v

int add2(int a, int b)
{
    return a + b;
}

int choose(int c, int a, int b)
{
    return c ? a : b;
}

int count(int n)
{
    int i = 0;

    while (i < n) {
        i++;
    }
    return i;
}

int twice(int a)
{
    return add2(a, a);
}

int first(int n, ...)
{
    return n;
}

__interrupt void handler(void)
{
}

int selector;

int pick(void)
{
    int r;

    switch (selector) {
    case 0: r = 10; break;
    case 1: r = 11; break;
    case 2: r = 12; break;
    case 3: r = 13; break;
    default: r = 0; break;
    }
    return r;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
