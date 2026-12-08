/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x3B06
// asm-seq: LIT 7 | LIT 0 | ADD
// asm-seq: STL -4 | LDL -4 | LIT 1 | ADD | STL -4 | LDL -4
// asm-seq: RET | LIT 99 | DROP
// asm { ... } blocks (spec/lang/holyc32-v1.md#inline-native-code). In main:
//   LIT 20; LIT 22; ADD, stored to result              result = 42
//   LIT 5; CALL &Double, added to result               result = 52
//   LIT 7; LIT 0; ADD, added to result                 result = 59
//   Dead returns before its asm block runs.
//   Bump: v = 5, then the asm adds 1 to v's slot (FP - 4, its first local): returns 6
//   result * 0x100 + Bump = 59 * 256 + 6 = 15110 = 0x3B06
// The asm-seq lines prove the blocks are a peephole barrier: "LIT 0; ADD" would be removed,
// "STL n; LDL n" across the block's edges would become "DUP; STL n", and the instructions after
// Dead's RET would be dropped as unreachable.
I32 result;

I32 Double(I32 x)
{
    return x * 2;
}

U0 Dead()
{
    return;
    asm { LIT 99; DROP }
}

I32 Bump()
{
    I32 v;

    v = 5;
    asm {
        LDL -4
        LIT 1
        ADD
        STL -4
    }
    return v;
}

I32 main()
{
    asm {
        LIT 20; LIT 22; ADD
        LIT &result; STORE
    }
    asm { LIT 5; CALL &Double; LIT &result; LOAD; ADD; LIT &result; STORE }
    asm { LIT 7; LIT 0; ADD; LIT &result; LOAD; ADD; LIT &result; STORE; LIT -3; LIT 3; ADD; DROP }
    Dead;
    return result * 0x100 + Bump;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
