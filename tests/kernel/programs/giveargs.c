/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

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
