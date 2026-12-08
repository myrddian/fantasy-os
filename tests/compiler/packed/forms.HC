/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#if __CONS32_ISA__ != 6 || __CONS32_PROFILE__ != 1
#error packed native code must have the extended instruction profile
#endif

U32 Data = 7;
U32 *Pointer = &Data;

U0 Probe() {
    asm {
        LIT.long &Data
        DROP
        NOP
        LIT.long 1
        DROP
        LIT.short 127
        DROP
        RDCTX.short 18
        DROP
    }
}

I32 main() {
    Probe();
    return *Pointer + 35;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
