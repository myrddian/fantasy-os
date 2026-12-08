/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Exports Twice, a global function linked with --export Twice, for USE to call through the symbol
 * table while this program runs. When it exits, Twice is withdrawn. */

int Twice(int x)
{
    return 2 * x;
}

int main(void)
{
    TaskSleep(500);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
