/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2A
// cc: --auto-inline
// asm-not: CALL small
// asm: CALL keep_call

__shared U32 counter;

inline U32 small(U32 x)
{
    return x + counter;
}

__noinline U32 keep_call(U32 x)
{
    return x - 1;
}

__always_inline U32 twice(U32 x)
{
    return x + x;
}

I32 main()
{
    counter = 3;
    return keep_call(twice(small(17)) + 3);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
