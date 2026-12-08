/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Global value numbering and store-to-load forwarding (docs/superpowers/specs/2026-11-30-compiler-
// ssa-design.md, step 3), checked by run_ssa.sh. `// ssa-count: FUNC N TEXT` needs exactly N lines
// with TEXT in the dump of FUNC, and `// ssa-report: FUNC TEXT` a --ssa-report line of FUNC that
// ends with TEXT.
// A tracked load that a dominating one of the same address and memory state makes redundant goes,
// across a join whose arms clobber other objects and around a loop's back edge; a tracked store
// forwards its value; fresh, device, call-clobbered and pointer-clobbered loads all stay.
// ssa-count: queue_first.opt 1 LOAD.tracked
// ssa-count: diamond_load_after_join.opt 1 LOAD.tracked
// ssa-count: diamond_clobbered.opt 2 LOAD.tracked
// ssa-count: store_then_load.opt 0 LOAD.tracked
// ssa-asm-not: store_then_load LOAD
// ssa-count: fresh_twice.opt 2 LOAD.fresh
// ssa-count: device_twice.opt 2 LOAD.device
// ssa-count: call_between.opt 2 LOAD.tracked
// ssa-count: pointer_store_between.opt 2 LOAD.tracked
// ssa-count: loop_invariant.opt 1 LOAD.tracked
// ssa-count: loop_clobbered.opt 2 LOAD.tracked
// ssa-report: loop_invariant gvn-loop g
// ssa-report: loop_invariant reused 1 forwarded 0 hoisted 0
// ssa-report: store_then_load reused 0 forwarded 1 hoisted 0
// ssa-report: call_between reused 0 forwarded 0 hoisted 0

int a[8];
int g;
int h;
volatile int v;
__device int dev;

void bump(void)
{
    g++;
}

int queue_first(int i)
{
    if (a[i])
        return a[i];
    return -1;
}

int diamond_load_after_join(int c)
{
    int x = g;

    if (c)
        h = 1;
    else
        h = 2;
    return x + g;
}

int diamond_clobbered(int c)
{
    int x = g;

    if (c)
        h = 1;
    else
        g = 2;
    return x + g;
}

int store_then_load(int c)
{
    g = c + 5;
    h = 1;
    return g;
}

int fresh_twice(void)
{
    return v + v;
}

int device_twice(void)
{
    return dev - dev;
}

int call_between(void)
{
    int x = g;

    bump();
    return x + g;
}

int pointer_store_between(int *p)
{
    int x = g;

    *p = 1;
    return x + g;
}

int loop_invariant(int n)
{
    int x = g;
    int i;

    for (i = 0; i < n; i++) {
        x += g;
        h = i;
    }
    return x;
}

int loop_clobbered(int n)
{
    int x = g;
    int i;

    for (i = 0; i < n; i++) {
        x += g;
        g = i;
    }
    return x;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
