/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <stdlib.h>

/* Frees a block twice. The C library's heap finds the second free is not of a live block and
 * calls abort, which prints `abort` and ends the program with -1 (spec/abi/elf-v1.md#the-c-library).
 * Exits 0 if it was not stopped. */

int main(void)
{
    char *p = malloc(20);

    free(p);
    free(p);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
