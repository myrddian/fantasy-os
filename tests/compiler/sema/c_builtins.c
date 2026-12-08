/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The kernel builtins (spec/lang/c-builtins-v1.md) are reserved names, so C mode accepts them
// as standard C syntax: calls and a function specifier, with no HolyC32 construct involved.
#include <stdint.h>

static uint32_t ctx_a[8];
static uint32_t ctx_b[8];

static __interrupt void tick(void);
void (*handler)(void) = tick;

void kernel(void)
{
    __builtin_di();
    __builtin_setivec(tick);
    __builtin_setivec(&tick);
    __builtin_switch_context(ctx_a, ctx_b);
    __builtin_switch_context(0, ctx_a);
    __builtin_ei();
}

static void __interrupt tick(void)
{
    return;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
