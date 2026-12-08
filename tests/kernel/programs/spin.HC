// SPIN, for the shell's background and kill tests: it loops in its own code until it is killed.

volatile U32 spins;

for (;;) {
    spins++;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
