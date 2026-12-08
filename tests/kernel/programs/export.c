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
