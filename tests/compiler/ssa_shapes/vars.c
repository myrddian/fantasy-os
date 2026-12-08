/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Frame slots as SSA variables (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, step 2),
// checked by run_ssa.sh. A word local reached only by LDL and STL of its own offset becomes an SSA
// variable; an address-taken local, a variadic function and a record result's pointer stay
// memory. `// ssa-not:` needs the text absent from the dump, `// ssa-refused:` a refusal line of
// --ssa-report.
// ssa-not: counter LDL
// ssa-not: counter STL
// ssa-has: counter = PHI
// ssa-has: addr_taken LDL
// ssa-has: addr_taken LEAL
// ssa-refused: vararg_sum variadic
// ssa-has: ret_record LDL

struct record {
    int a;
    int b;
};

struct record shared_record;

void take(int *p)
{
    *p += 1;
}

int counter(int n)
{
    int i;
    int s = 0;

    for (i = 0; i < n; i++) {
        s += i;
    }
    return s;
}

int addr_taken(void)
{
    int x = 1;

    take(&x);
    return x;
}

int vararg_sum(int n, ...)
{
    return n;
}

struct record ret_record(void)
{
    return shared_record;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
