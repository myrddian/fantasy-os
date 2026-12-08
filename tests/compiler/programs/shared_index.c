/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x111F
// asm-seq: LIT 2 | SHL | ADD | DUP | LIT 4 | SUB | LOAD | SWAP | STORE
// asm-seq: LIT 2 | SHL | ADD | DUP | LIT 4 | ADD | LOAD | SWAP | STORE

/* A same-array copy shares its address on the data stack. An unrelated destination keeps
 * its own base, and a volatile index still needs both reads. */
static unsigned data[] = { 11, 17, 23, 29, 31 };
static unsigned other[5];
static volatile unsigned index_checks;

static void copy_before(unsigned i)
{
    data[i] = data[i - 1];
}

static void copy_after(unsigned i)
{
    data[i] = data[i + 1];
}

static void copy_to_other(unsigned i)
{
    other[i] = data[i - 1];
}

static void copy_with_volatile_index(void)
{
    volatile unsigned i = 1;

    data[i] = data[i - 1];
    index_checks = i;
}

int main(void)
{
    copy_before(2);
    copy_after(3);
    copy_to_other(4);
    copy_with_volatile_index();
    if (other[4] != 31 || data[1] != 11 || index_checks != 1) {
        return 0;
    }
    return (int)((data[2] << 8) | data[3]);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
