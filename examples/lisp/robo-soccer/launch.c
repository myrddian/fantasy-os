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
