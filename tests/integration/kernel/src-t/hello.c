/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

/* /SRC/T/hello.c, the program object of the compile-link-run test (kernel/cc_ld.sh). cons32.h and
 * string.h come from /SYS/INCLUDE and greet.h from the current directory. */
#include <cons32.h>
#include <string.h>

#include "greet.h"

int main(int argc, char **argv)
{
    Greet(argv[0]);
    Print("twice %d, argc %d\n", Twice((int)strlen("abc")), argc);
    return 7;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
