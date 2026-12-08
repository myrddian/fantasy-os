/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "../kernel.h"

/* The self-host kernel's KernelMain (tests/integration/selfhost.sh), in place of main.c: in
 * /SRC/CC it runs /BIN/MAKE, whose MAKEFILE builds the compiler from its own sources, waits for
 * it and prints one line with its exit code and the time. It halts with TOS 600D only when make
 * exits 0, and with BAD when /SRC/CC is missing, make cannot start or exits with anything else. */

#define MAKE_PASSED 0x600Du
#define MAKE_FAILED 0xBADu

void KernelMain(void)
{
    int32_t code;

    if (DirChange("/SRC/CC") != 0) {
        console_print("SELFHOST: no /SRC/CC\n");
        kernel_halt(MAKE_FAILED);
        return;
    }
    code = TaskRunWith("/BIN/MAKE", NULL, TASK_INTERACTIVE, 0u);
    if (code >= 0) {
        code = TaskWait(code);
    }
    console_print("SELFHOST make: exit %d at %u ms\n", code, TimeMs());
    kernel_halt(code == 0 ? MAKE_PASSED : MAKE_FAILED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
