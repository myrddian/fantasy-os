// expect: 0x7
// screen: exiting
// stacks: any
// exit halts with its status as TOS, from inside the call.
#include <cons32.h>
#include <stdlib.h>

int main(void)
{
    Print("exiting");
    exit(7);
    return 5;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
