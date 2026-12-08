/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Constant propagation and dead code (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md,
// step 3), checked by run_ssa.sh. `// ssa-asm: FUNC TEXT` needs TEXT in the --ssa -S code of FUNC
// and `// ssa-asm-not: FUNC TEXT` needs it absent; the dump of FUNC.opt is the SSA after the
// passes. A constant meets through a join and folds, a branch on it loses its dead arm, a
// division by a constant zero keeps its DIV used or not, an unused ADD goes and an unused fresh
// load stays.
// ssa-has: join_const.opt = LIT 8
// ssa-asm: join_const LIT 8
// ssa-asm-not: join_const SHL
// ssa-asm: dead_arm LIT 10
// ssa-asm-not: dead_arm LIT 20
// ssa-asm: div_by_zero_const DIV
// ssa-asm: dead_division DIV
// ssa-asm-not: unused_add ADD
// ssa-asm: fresh_unused LOAD
// ssa-has: fresh_unused.opt LOAD.fresh

volatile int v;

int join_const(int c)
{
    int x = c ? 4 : 4;

    return x * 2;
}

int dead_arm(int c)
{
    int k = 3;

    if (c)
        k = 3;
    if (k == 3)
        return 10;
    return 20;
}

int div_by_zero_const(int c)
{
    int z = 0;

    if (c)
        z = 0;
    return 7 / z;
}

int dead_division(int c)
{
    int z = 0;
    int q;

    if (c)
        z = 0;
    q = 7 / z;
    return c;
}

int unused_add(int a, int b)
{
    int t = a + b;

    return a;
}

int fresh_unused(void)
{
    int t = v;

    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
