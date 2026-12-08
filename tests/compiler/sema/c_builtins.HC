/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The C builtins are accepted in HolyC32 too (spec/lang/c-builtins-v1.md), beside the HolyC32
// forms of the same operations.
U32 ctx_a[8];
U32 ctx_b[8];

__interrupt U0 Tick();
interrupt U0 Tock();

U0 Kernel()
{
    __builtin_di();
    __builtin_setivec(Tick);
    __builtin_setivec(Tock);
    SetInterruptHandler(Tick);
    __builtin_switch_context(ctx_a, ctx_b);
    __builtin_ei();
}

__interrupt U0 Tick()
{
}

interrupt U0 Tock()
{
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
