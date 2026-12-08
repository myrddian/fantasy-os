/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x334E
// Calls without parentheses (spec/lang/holyc32-v1.md): a function with no parameters, or whose
// parameters all have defaults, is called by its bare name; &Name is its address.
//   Beep; Beep; Beep;          count = 3
//   r = Ten + Add              10 + (1 + 2) = 13
//   fp = &Twice                an address, no call
//   r = r * 100 + fp(count)    1300 + 2 * 3 = 1306
//   r += Add(5)                + (5 + 2) = 1313
//   Beep();                    count = 4
//   r * 10 + count             13130 + 4 = 13134 = 0x334E
I32 count;

U0 Beep()
{
    count++;
}

I32 Ten()
{
    return 10;
}

I32 Add(I32 a = 1, I32 b = 2)
{
    return a + b;
}

I32 Twice(I32 x)
{
    return 2 * x;
}

I32 (*fp)(I32);

I32 main()
{
    I32 r;

    Beep;
    Beep;
    Beep;
    r = Ten + Add;
    fp = &Twice;
    r = r * 100 + fp(count);
    r += Add(5);
    Beep();
    return r * 10 + count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
