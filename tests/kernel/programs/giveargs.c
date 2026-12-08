#include <kernel.h>

/* Gives back the run that holds its arguments, which the kernel placed (spec/abi/kernel-v2.md#
 * programs) and PagesTake did not give it, so PagesGive ends it with -11. argv's table starts the
 * run. Exits 0 if it was not stopped. */

int main(int argc, char **argv)
{
    PagesGive((uint32_t)argv & ~4095u);
    return argc - argc;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
