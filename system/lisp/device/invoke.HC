/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/*
 * The catalog supplies the exact fixed arity of a native function returning
 * a single word. LDL slots are the three parameters of this routine, in
 * declaration order. Each path pushes canonical words in C argument order
 * and performs CALLI, then forwards the sole result directly to our caller.
 */
#define ARG0 LDL -12; LOAD
#define ARG1 LDL -12; LIT 4; ADD; LOAD
#define ARG2 LDL -12; LIT 8; ADD; LOAD
#define ARG3 LDL -12; LIT 12; ADD; LOAD
#define ARG4 LDL -12; LIT 16; ADD; LOAD
#define ARG5 LDL -12; LIT 20; ADD; LOAD
#define ARG6 LDL -12; LIT 24; ADD; LOAD
#define ARG7 LDL -12; LIT 28; ADD; LOAD
#define INVOKE LDL -4; CALLI; LEAVE; RET

I32 lisp_device_invoke(const U0 *target, U32 count, const U32 *words)
{
    switch (count) {
    case 0: asm { INVOKE }
    case 1: asm { ARG0; INVOKE }
    case 2: asm { ARG0; ARG1; INVOKE }
    case 3: asm { ARG0; ARG1; ARG2; INVOKE }
    case 4: asm { ARG0; ARG1; ARG2; ARG3; INVOKE }
    case 5: asm { ARG0; ARG1; ARG2; ARG3; ARG4; INVOKE }
    case 6: asm { ARG0; ARG1; ARG2; ARG3; ARG4; ARG5; INVOKE }
    case 7: asm { ARG0; ARG1; ARG2; ARG3; ARG4; ARG5; ARG6; INVOKE }
    case 8: asm { ARG0; ARG1; ARG2; ARG3; ARG4; ARG5; ARG6; ARG7; INVOKE }
    }
    return -4;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
