/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

#include <kernel.h>

LispValue maze_key(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue wait;
    if (!lisp_take(world, &args, &wait) || args != LISP_NIL) {
        return lisp_error(world, "program-error: %MAZE-KEY expects a wait flag");
    }
    if (wait == LISP_NIL && !KeyAvail()) {
        return LISP_NIL;
    }
    return lisp_fixnum(GetChar());
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
