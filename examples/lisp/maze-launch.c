/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo-start.h"

#include <cons32.h>
#include <kernel.h>

static int32_t choose_demo(void)
{
    cons32_puts("Native Lisp demos\n"
                "1  Maze training in text\n"
                "2  First-person 3D maze\n"
                "3  Star Seeker sprites and music\n"
                "4  Graphics and sound workers\n"
                "Q  Return to the Lisp prompt\n");
    for (;;) {
        int32_t key = GetChar();
        if ((key >= '1' && key <= '4') || key == 'q' || key == 'Q' || key == 27) {
            return key;
        }
    }
}

static bool run_demo(LispWorld *world, int32_t choice)
{
    if (choice == '4') {
        return lisp_demo_load(world, "/DEMO/LISP/AV.C32M") &&
               lisp_demo_call(world, "(av-start)");
    }
    if (!lisp_demo_load(world, "/DEMO/LISP/MAZE.C32M")) {
        return false;
    }
    if (choice == '1') {
        return lisp_demo_call(world, "(mz-demo 81 8 6)");
    }
    return lisp_demo_load(world, "/DEMO/LISP/VIEWS.C32M") &&
           lisp_demo_call(world, choice == '2' ? "(mz3-winner)" : "(mz3-cute)");
}

bool lisp_application_start(LispWorld *world, bool prepare_only)
{
    int32_t choice = prepare_only ? 0 : choose_demo();
    cons32_puts("Loading native demo modules...\n");
    if (!lisp_demo_libraries(world)) {
        return false;
    }
    if (prepare_only) {
        return lisp_demo_load(world, "/DEMO/LISP/MAZE.C32M") &&
               lisp_demo_load(world, "/DEMO/LISP/VIEWS.C32M") &&
               lisp_demo_load(world, "/DEMO/LISP/AV.C32M");
    }
    return choice < '1' || choice > '4' || run_demo(world, choice);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
