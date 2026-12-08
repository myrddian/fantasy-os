/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

LispValue lisp_string_search(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue pattern, text, start, end, reverse;
    if (!lisp_take(world, &args, &pattern) || !lisp_take(world, &args, &text) ||
        !lisp_take(world, &args, &start) || !lisp_take(world, &args, &end) ||
        !lisp_take(world, &args, &reverse) || args != LISP_NIL) {
        return lisp_error(
            world, "program-error: STRING-SEARCH needs pattern, text, start, end and from-end");
    }
    const LispValue *str = lisp_object(world, text, LISP_STRING);
    const LispValue *needle = lisp_object(world, pattern, LISP_STRING);
    if (str == NULL || needle == NULL || ((start | end) & 3u) != 0) {
        return lisp_error(world, "type-error: expected strings and fixnum bounds");
    }
    int32_t lo = lisp_number(start), hi = lisp_number(end);
    if (lo < 0 || hi < lo || (uint32_t)hi > str[0]) {
        return lisp_error(world, "index-error: invalid search bounds");
    }
    hi -= (int32_t)needle[0];
    for (int32_t i = reverse == LISP_NIL ? lo : hi; i >= lo && i <= hi;
         i += reverse == LISP_NIL ? 1 : -1) {
        if (memcmp(str + 1 + i, needle + 1, sizeof(*str) * needle[0]) == 0) {
            return lisp_fixnum(i);
        }
    }
    return LISP_NIL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
