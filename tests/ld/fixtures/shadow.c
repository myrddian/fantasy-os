// expect: 0x3E8
// A program that defines its own abs keeps it, and ld links the C library's abs only into the
// library's own calls (tests/ld/libc.sh). exit is the library's, which ends the task.
#include <stdlib.h>

int abs(int x)
{
    return x + 1003;
}

int main(void)
{
    exit(abs(-3));
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
