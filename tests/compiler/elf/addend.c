/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x1107
// A static initializer &array[3] is a .rel.data entry naming array with the addend 12 in place
// (spec/abi/elf-v1.md#relocations). Linked at 00100000, p must point at array[3] there.
int array[5];
int *p = &array[3];

int main(void)
{
    array[3] = 7;
    return *p + (p == &array[3]) * 0x100 + ((unsigned)p >= 0x00100000u) * 0x1000;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
