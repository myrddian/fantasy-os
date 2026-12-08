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
