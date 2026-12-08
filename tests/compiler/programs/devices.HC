/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0A030145
// screen:      DEVICE OK
// device declarations are volatile lvalues at fixed addresses (spec/lang/holyc32-v1.md,
// spec/devices/mmio-v2.md). Put writes character and attribute bytes into text RAM at cell
// (x, y), offset 2 * (80y + x), so "DEVICE OK" at (5, 3) is row 3 after five spaces. The result:
//   TEXT_RAM[2 * (80 * 3 + 5)]  the 'D' just written      0x44
//   TEXT_MODE << 8              MODE reads back 1         0x100
//   CURSOR << 16                CURSOR reads back 0x0A03  0x0A030000
//   *mode_ptr == 1              a static pointer to a device, initialized with its address: 1
//   sum                                                   0x0A030145
device U8 TEXT_RAM[4800] @ 0xF0057000;
device U32 TEXT_MODE @ 0xF0056000;

volatile U32 *mode_ptr = &TEXT_MODE;

U0 Put(I32 x, I32 y, U8 *s)
{
    I32 i = 2 * (80 * y + x);

    while (*s) {
        TEXT_RAM[i] = *s;
        TEXT_RAM[i + 1] = 0x1F;
        s++;
        i += 2;
    }
}

I32 main()
{
    device U32 CURSOR @ 0xF0056004;

    TEXT_MODE = 1;
    Put(5, 3, "DEVICE OK");
    CURSOR = 0x0A03;
    return TEXT_RAM[2 * (80 * 3 + 5)] + (TEXT_MODE << 8) + (CURSOR << 16) + (*mode_ptr == 1);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
