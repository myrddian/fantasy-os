/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x14161002
// Tagged-word intrinsics (spec/lang/holyc32-v1.md#tagged-words, spec/isa/native-v1.md): Fix
// encodes a 30-bit fixnum (tag 0, payload in bits 31:2), Cons allocates a pair (tag 1), Car and
// Cdr read it, Tag is the low two bits, Unfix checks tag 0 and sign-extends the payload.
//   a      = Unfix(Car(Cons(Fix(20), Fix(22))))   20  -> 20 << 24 = 0x14000000
//   b      = Unfix(Cdr(p))                         22  -> 22 << 16 = 0x00160000
//   t      = Tag(p)                                 1  ->  1 << 12 = 0x00001000
//   t0     = Tag(Fix(-7))                           0  ->  0 << 8
//   neg    = Unfix(Fix(-7)) + 7                     0  ->  0 << 4
//   second = Unfix(Car(Cdr(Cons(Fix(1), Cons(Fix(2), Fix(0))))))   2
//   sum 0x14161002. Car(Cons(Fix(20), Fix(22))) itself is the fixnum word 20 << 2 = 0x50, else
//   main returns 0xBAD.
static U32 arena[17];

I32 main()
{
    U32 start = ((U32)arena + 7) & ~7;
    U32 region[3] = {start, start, start + 64};
    __builtin_pairset(region);
    U32 p = Cons(Fix(20), Fix(22));
    I32 a = Unfix(Car(p));
    I32 b = Unfix(Cdr(p));
    U32 t = Tag(p);
    U32 t0 = Tag(Fix(-7));
    I32 neg = Unfix(Fix(-7)) + 7;
    U32 list = Cons(Fix(1), Cons(Fix(2), Fix(0)));
    I32 second = Unfix(Car(Cdr(list)));

    if (Car(Cons(Fix(20), Fix(22))) != 0x50)
        return 0xBAD;
    return (a << 24) + (b << 16) + (t << 12) + (t0 << 8) + (neg << 4) + second;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
