/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Tree order in step 4's schedule (compiler/ssa_settle.c, compiler/ssa_sched.c), checked by
// run_ssa.sh. Each function has leaves (an argument's slot or a constant) before a value computed
// from another argument, in an operation that takes three words or in nested operations whose
// order matters. The leaves are pushed where the computed value's tree starts, as the tree walker
// wrote them, so the computed values stay on the stack: no PUT to a slot and PICK back, and no
// SWAP. The functions return nothing and keep their arguments where the caller pushed them.
// ssa-asm-not: three_words PUT
// ssa-asm-not: three_words SWAP
// ssa-asm-not: leaf_between PUT
// ssa-asm-not: leaf_between SWAP
// ssa-asm-not: nested PUT
// ssa-asm-not: nested SWAP
// ssa-asm-not: store_sum PUT
// ssa-asm-not: store_sum SWAP

int g;

void put3(int a, int b, int c)
{
    g = a ^ b ^ c;
}

void three_words(int a, int x)
{
    put3(1, a, x << 2);
}

void leaf_between(int a, int x)
{
    put3(x >> 1, a, x << 2);
}

void nested(int a, int b)
{
    g = 7 - (b - (a << 2));
}

void store_sum(int *p, int a, int b)
{
    p[a] = b - (a << 3);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
