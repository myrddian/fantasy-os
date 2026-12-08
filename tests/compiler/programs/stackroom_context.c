/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0xF

static unsigned return_room(void)
{
    return __builtin_stackroom();
}

static unsigned data_room(unsigned x)
{
    unsigned value = x * 7u;

    return __builtin_stackroom() + value;
}

int main(void)
{
    unsigned return_limit = __builtin_rdctx(4);
    unsigned return_top = __builtin_rdctx(1);
    unsigned data_limit;
    unsigned data_top;
    unsigned room;
    unsigned value;

    /* CALL leaves 2,048 bytes. Saving the caller's frame consumes the next word. */
    __builtin_wrctx(4, return_top - 2052u);
    room = return_room();
    __builtin_wrctx(4, return_limit);

    /* The callee stores its argument and local in its frame before testing DSP. */
    data_limit = __builtin_rdctx(2);
    data_top = __builtin_rdctx(0);
    __builtin_wrctx(2, data_top - 2048u);
    value = data_room(2);
    __builtin_wrctx(2, data_limit);
    return (room << 16) | value;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
