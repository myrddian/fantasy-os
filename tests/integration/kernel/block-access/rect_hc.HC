/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_block.h>

// The rectangle operations from HolyC32: the cons32_block.h wrappers, then the MOVER, FILLR and
// MOVEK mnemonics in an asm block on a global descriptor. Exits 87 when every byte matches.

static U8 tile[8 * 6];
static U8 page[32 * 16];
static Cons32Rect desc;

static I32 page_is(I32 x, I32 y, U8 value)
{
    return page[y * 32 + x] == value;
}

static I32 wrappers()
{
    Cons32Rect r;
    I32 i;

    for (i = 0; i < 48; i++) {
        tile[i] = i % 3 ? i + 1 : 0;
    }
    cons32_rect_set(&r, page + 32 + 2, tile, 32, 8, 8, 6);
    if (cons32_copy_rect(&r) || !page_is(3, 1, 2) || !page_is(9, 6, 48)) {
        return 1;
    }
    cons32_rect_set(&r, page + 32 * 9, 0, 32, 0, 32, 2);
    r.src = 0xEE;
    if (cons32_fill_rect(&r) || !page_is(0, 9, 0xEE) || !page_is(31, 10, 0xEE)) {
        return 2;
    }
    cons32_rect_set(&r, page + 32 * 9 + 1, tile, 32, 8, 8, 2);
    r.key = 0;
    if (cons32_copy_rect_key(&r) || !page_is(1, 9, 0xEE) || !page_is(2, 9, 2)) {
        return 3;
    }
    return 0;
}

// Each block leaves the data stack as it found it: the operation's result is dropped.
static I32 mnemonics()
{
    cons32_rect_set(&desc, page + 32 * 12, 0, 32, 0, 4, 2);
    desc.src = 0x11;
    asm {
        LIT &desc
        FILLR
        DROP
    }
    cons32_rect_set(&desc, page + 32 * 12 + 8, tile, 32, 8, 3, 2);
    asm {
        LIT &desc
        MOVER
        DROP
    }
    cons32_rect_set(&desc, page + 32 * 12 + 16, tile, 32, 8, 3, 2);
    desc.key = 0;
    asm {
        LIT &desc
        MOVEK
        DROP
    }
    if (!page_is(3, 13, 0x11) || !page_is(4, 13, 0) || !page_is(8, 12, 0) ||
        !page_is(10, 13, 11) || !page_is(16, 12, 0) || !page_is(17, 12, 2)) {
        return 4;
    }
    return 0;
}

I32 main()
{
    I32 failed = wrappers();

    if (!failed) {
        failed = mnemonics();
    }
    return failed ? failed : 87;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
