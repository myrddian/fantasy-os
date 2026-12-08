/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>

/* Defines TaskYield, a name the kernel exports, and is linked with --export TaskYield, so TaskRun
 * refuses it with -2 and the console names the symbol (spec/abi/kernel-v1.md#programs). */

void TaskYield(void)
{
}

int main(void)
{
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
