/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x2A
// asm-not: CALL reshape
// asm-not: CALL select_pair

struct pair { int x, y; };

__always_inline struct pair reshape(struct pair p, int delta);

__always_inline int select_pair(struct pair p)
{
    switch (p.x) {
    case 1: return p.y;
    case 2: return p.x * p.y;
    default: return p.x;
    }
}

int main(void)
{
    struct pair p = {2, 3};

    /* The selector itself expands a switch. The caller's table and the callee's private
     * record result and parameter storage must survive nested expansions. */
    switch (select_pair(reshape(p, 4))) {
    case 14: return p.x * p.y + 36;
    default: return 0;
    }
}

struct pair reshape(struct pair p, int delta)
{
    p.y += delta;
    return p;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
