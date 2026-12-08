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
