/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// SPLIT, for the shell test: it defines a global Split, a name the shell's own helpers once
// exported, so it loads while the shell runs only because the shell exports nothing
// (spec/abi/kernel-v1.md#programs).
I32 Split(I32 a, I32 b)
{
    return a + b;
}

"SPLIT %d\n", Split(1, 2);

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
