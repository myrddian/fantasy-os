/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Memory states and bases (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2),
// checked by run_ssa.sh against --ssa-dump: each access names its base after its memory states,
// a store or call makes a new state, and a fresh load keeps its own step of the chain.
// ssa-has: store_global = STORE.tracked
// ssa-has: store_global @a:0..4
// ssa-has: store_global @b:0..4
// ssa-has: store_pointer @ptr
// ssa-has: call_clobbers = CALL notify m
// ssa-count: fresh_twice 2 = LOAD.fresh
// ssa-has: fresh_twice @v:0..4
// ssa-has: fresh_twice -> m
// ssa-has: store_layout @ptr

int a;
int b;
volatile int v;

extern char __bss_end[];

int notified;

void notify(void)
{
    notified++;
}

int store_global(void)
{
    a = 1;
    return b;
}

void store_pointer(int *p)
{
    *p = 1;
}

int call_clobbers(void)
{
    a = 1;
    notify();
    return a;
}

int fresh_twice(void)
{
    return v + v;
}

void store_layout(void)
{
    __bss_end[0] = 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
