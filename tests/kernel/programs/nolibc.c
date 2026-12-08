#include <stdlib.h>

/* Linked with --nostdlib, so malloc stays an import, and the kernel does not export it: TaskRun
 * refuses the program with -10 and the console names malloc (spec/abi/elf-v1.md#the-c-library).
 * It defines its own __cc_libc_init, which every program object's entry calls, so that malloc is
 * the one import nobody exports. */

void __cc_libc_init(void)
{
}

int main(void)
{
    return malloc(16) == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
