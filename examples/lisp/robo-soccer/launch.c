/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo-start.h"

#include <cons32.h>

bool lisp_application_start(LispWorld *world, bool prepare_only)
{
    if (!lisp_demo_libraries(world) || !lisp_demo_load(world, "/DEMO/LISP/ROBO.C32M")) {
        return false;
    }
    cons32_puts("Robo-Soccer: native trainer ready.\n");
    return prepare_only || lisp_demo_call(world, "(rs-show)");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
