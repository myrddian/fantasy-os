/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x600D
// cc: --frameless-leaves
// asm-seq: LIT 101 | RET
// asm-seq: ENTER 0 | LIT 102 | LEAVE | RET
// asm-seq: ENTER 0 | RDCTX 6

static int leaf(void)
{
    return 101;
}

static int nested(void)
{
    return leaf() - 98;
}

static int argument(int value)
{
    return value + 1;
}

static int variadic(int value, ...)
{
    return value;
}

static int frame_pointer(void)
{
    return __builtin_rdctx(6) != 0;
}

int public_leaf(void)
{
    return 102;
}

int main(void)
{
    int (*volatile through_pointer)(void) = leaf;
    int i;
    int total = 0;

    for (i = 0; i < 256; i++) {
        total += leaf();
    }
    if (total != 25856 || public_leaf() != 102 || nested() != 3 || through_pointer() != 101 ||
        argument(6) != 7 ||
        variadic(13, 200) != 13 || !frame_pointer()) {
        return 1;
    }
    return 0x600D;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
