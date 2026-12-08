/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <kernel.h>
#include <string.h>

static bool integer(LispWorld *world, LispValue *args, int32_t *result)
{
    LispValue value;
    if (!lisp_take(world, args, &value) || (value & 3u) != 0) {
        lisp_error(world, "type-error: expected a console coordinate or attribute");
        return false;
    }
    *result = lisp_number(value);
    return true;
}

LispValue lisp_text_console(LispWorld *world, const char *name, LispValue args)
{
    int32_t x, y;
    if (strcmp(name, "CONSOLE-CURSOR") == 0) {
        if (!integer(world, &args, &x) || !integer(world, &args, &y) || args != LISP_NIL) {
            return lisp_error(world, "program-error: CONSOLE-CURSOR takes x and y");
        }
        ConGoto(x, y);
    } else if (strcmp(name, "CONSOLE-ROW") == 0) {
        int32_t attr;
        LispValue value, previous = LISP_NIL;
        if (!integer(world, &args, &y) || !lisp_take(world, &args, &value) ||
            !integer(world, &args, &attr) ||
            (args != LISP_NIL && !lisp_take(world, &args, &previous)) || args != LISP_NIL ||
            attr < 0 || attr > 255) {
            return lisp_error(world, "program-error: CONSOLE-ROW takes y, string and attribute");
        }
        const LispValue *str = lisp_object(world, value, LISP_STRING);
        const LispValue *old = lisp_object(world, previous, LISP_STRING);
        if (str == NULL || (previous != LISP_NIL && old == NULL)) {
            return lisp_error(world, "type-error: expected a console row string");
        }
        int32_t width, height;
        ConSize(&width, &height);
        if (y >= 0 && y < height) {
            for (x = 0; x < width; x++) {
                uint32_t scalar = (uint32_t)x < str[0] ? str[x + 1] : ' ';
                if (old != NULL && scalar == ((uint32_t)x < old[0] ? old[x + 1] : ' ')) {
                    continue;
                }
                int32_t cell = lisp_console_cell(scalar);
                ConPutAt(x, y, cell < 0 ? '?' : (uint8_t)cell, (uint8_t)attr);
            }
        }
    } else if (args != LISP_NIL) {
        return lisp_error(world, "program-error: unexpected console argument");
    } else if (strcmp(name, "CONSOLE-PENDING-P") == 0) {
        return EventAvail() ? LISP_TRUE : LISP_NIL;
    } else if (strcmp(name, "CONSOLE-CLEAR") == 0) {
        ConClear();
    } else {
        ConSize(&x, &y);
        return lisp_cons(world, lisp_fixnum(x), lisp_fixnum(y));
    }
    return LISP_NIL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
