/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

U32 Data = 7;
U32 *Pointer = &Data;

U0 Probe() {
    asm {
        NOP
        LIT.long &Data
        DROP
        LIT.long &Pointer
        DROP
        NOP
    }
}

I32 main() {
    Probe();
    return *Pointer + 35;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
