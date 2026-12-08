/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The HolyC32 words are ordinary identifiers in C, and a bare string statement is valid C.
typedef unsigned U32;
typedef int Bool;
struct class_holder { int class; };
int asm(int x) { return x; }

int main(void)
{
    U32 v = 1;
    Bool ok = 1;
    int U0 = 2, device = 3, interrupt = 4, Fix = 5;
    struct class_holder h;

    "valid C: an expression statement that does nothing";
    h.class = asm(U0);
    return (int)(v + ok + device + interrupt + Fix + h.class);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
