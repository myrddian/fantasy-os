/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

typedef struct IntrinsicMacro {
    const char *name;
    const char *form;
} IntrinsicMacro;

LispValue lisp_intrinsic_macro(LispWorld *world, LispValue name)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return LISP_NIL;
    }
    const LispValue *text = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    if (text == NULL || text[0] < 2u || text[0] > 7u) {
        return LISP_NIL;
    }
    static const IntrinsicMacro macros[] = {
        {"AND", "%AND"}, {"OR", "%OR"}, {"COND", "%COND"}, {"LOOP", "%LOOP-BLOCK"},
        {"DOLIST", "%DOLIST-BLOCK"}, {"DOTIMES", "%DOTIMES-BLOCK"}
    };
    for (uint32_t i = 0; i < sizeof(macros) / sizeof(macros[0]); i++) {
        if (text[1] == (uint32_t)macros[i].name[0] && lisp_named(world, name, macros[i].name)) {
            return lisp_intern(world, macros[i].form, strlen(macros[i].form));
        }
    }
    return LISP_NIL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
