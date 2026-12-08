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
