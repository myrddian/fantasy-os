/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <kernel.h>
#include <stddef.h>

#include "cons32.h"

/* CCBUILD, the session of the monitor run in kernel/cc_ld.sh: in /SRC/T it runs the steps of the
 * shell session's compile-link-run test, CC twice, LD and the linked HELLO, each with the default
 * heap so that the programs' own heap requests apply. It prints one line per step, with the exit
 * code and the time, and stops at the first that fails. Then it sleeps, so that the kernel does
 * not run it again, until the monitor's clock budget ends the run and writes the disk out. */

#define STEPS 4

static const char *const programs[STEPS] = { "/BIN/CC", "/BIN/CC", "/BIN/LD", "/SRC/T/HELLO" };
static const char *const arguments[STEPS] = {
    "hello.c", "-I INC util_with_long_name.HC", "-o HELLO hello.o util_with_long_name.o", NULL
};

static int run_steps(void)
{
    int i;

    for (i = 0; i < STEPS; i++) {
        int32_t id = TaskRunWith(programs[i], arguments[i], TASK_INTERACTIVE, 0);
        int32_t code = id < 0 ? id : TaskWait(id);

        cons32_print("CCBUILD %s: %d at %u ms\n", programs[i], code, TimeMs());
        if (code != (i == STEPS - 1 ? 7 : 0)) {
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    if (DirChange("/SRC/T") != 0) {
        cons32_print("CCBUILD: no /SRC/T\n");
    } else if (run_steps()) {
        cons32_print("CCBUILD done\n");
    }
    for (;;) {
        TaskSleep(1000u);
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
