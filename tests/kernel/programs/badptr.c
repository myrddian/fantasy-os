/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* Loads a word from 01000000, past RAM, which traps with a bus error (reason 12). The MCP debug
 * test (tests/integration/kernel/debug.sh) then inspects the crash and runs PATCHME. */

int main(void)
{
    return *(volatile int *)0x01000000;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
