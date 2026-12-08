/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "control.h"
#include "demo-start.h"
#include "execution.h"
#include "intro.h"
#include "music.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

static LispWorld world;
static const char starter[] = "(defun bot ()\n"
                              "  (if (eq (scan 1 :ahead) :wall)\n"
                              "      :right\n"
                              "      :forward))";

LispValue rm_eval(LispWorld *current, const char *text)
{
    LispValue form;
    if (!lisp_read(current, text, &form)) {
        return LISP_NIL;
    }
    return lisp_eval(current, form, LISP_NIL, 0);
}

LispValue rm_binding(LispWorld *current, const char *name)
{
    LispValue symbol = lisp_intern(current, name, (uint32_t)strlen(name));
    return lisp_lookup(current, symbol, LISP_NIL);
}

static bool defined(const char *name)
{
    LispValue key = lisp_intern(&world, name, (uint32_t)strlen(name));
    const LispValue *symbol = lisp_object(&world, key, LISP_SYMBOL);
    return symbol != NULL && symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND;
}

static bool new_game(char *message)
{
    if (!lisp_init(&world) || !lisp_demo_libraries(&world)) {
        return false;
    }
    LispValue seed = lisp_intern(&world, "*RM-START-SEED*", 15);
    lisp_proclaim_special(&world, seed, lisp_fixnum(TimeEdges() & LISP_FIX_MAX), true);
    return world.error == NULL && lisp_demo_load(&world, "/DEMO/LISP/FACTORY.C32M") &&
           lisp_load_compiled(&world, "/LISP/COMP.B2") &&
           rm_install_source(&world, starter, message, NULL);
}

int main(void)
{
    enum IntroChoice choice = rm_intro(&world);
    if (choice == INTRO_ERROR) {
        Print("Robo Maze title display unavailable\n");
        return 1;
    }
    if (choice == INTRO_QUIT) {
        return 0;
    }
    char message[RM_MESSAGE_BYTES] = {0};
    bool warm = choice == INTRO_RESUME;
    if (!warm && !new_game(message)) {
        rm_audio_close();
        Print("Robo Maze startup failed: %s\n", message[0] ? message : world.error);
        return 1;
    }
    /* Install new entry points in a legacy world without rerunning its factory initializer. */
    if ((warm && !defined("RM-SCAN-OFFSETS") &&
         !lisp_load_compiled(&world, "/DEMO/LISP/FACTORY.C32M")) ||
        (warm && !defined("%CC-PARAMETER-AT") && !lisp_load_compiled(&world, "/LISP/COMP.B2")) ||
        (!defined("EVOLVE") && !lisp_demo_load(&world, "/DEMO/LISP/EVOLVE.C32M"))) {
        rm_audio_close();
        Print("Robo Maze modules unavailable: %s\n", world.error);
        return 1;
    }
    return rm_game(&world, warm);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
