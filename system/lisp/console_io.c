/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "output.h"

#include <stdlib.h>
#include <string.h>

#define FORMAT_BYTES 4096u

static bool format_directive(LispOutput *out, uint32_t directive, LispValue *args)
{
    LispWorld *world = out->world;
    if (directive == '~' || directive == '%') {
        lisp_put_scalar(out, directive == '~' ? '~' : '\n');
        return true;
    }
    if (directive >= 'a' && directive <= 'z') {
        directive -= 'a' - 'A';
    }
    LispValue item;
    if (!lisp_take(world, args, &item)) {
        lisp_error(world, "program-error: missing format argument");
        return false;
    }
    if (directive == 'A' || directive == 'S') {
        lisp_render(out, item, directive == 'S');
    } else if ((directive == 'D' || directive == 'X') && (item & 3u) == 0) {
        lisp_put_number(out, lisp_number(item), directive == 'X' ? 16 : 10);
    } else {
        lisp_error(world, "type-error: invalid format argument or directive");
    }
    return world->error == NULL;
}

static bool format(LispOutput *out, LispValue control, LispValue args)
{
    LispWorld *world = out->world;
    const LispValue *string = lisp_object(world, control, LISP_STRING);
    if (string == NULL) {
        lisp_error(world, "type-error: expected a format string");
        return false;
    }
    for (uint32_t i = 1; i <= string[0] && world->error == NULL; i++) {
        if (string[i] != '~') {
            lisp_put_scalar(out, string[i]);
        } else if (++i > string[0]) {
            lisp_error(world, "program-error: incomplete format directive");
        } else if (!format_directive(out, string[i], &args)) {
            return false;
        }
    }
    return world->error == NULL;
}

LispValue lisp_format_string(LispWorld *world, LispValue control, LispValue args)
{
    char *buffer = malloc(FORMAT_BYTES);
    if (buffer == NULL) {
        return lisp_error(world, "storage-condition: format buffer");
    }
    LispOutput out = {0};
    out.world = world;
    out.bytes = buffer;
    out.capacity = FORMAT_BYTES;
    out.strict = true;
    LispValue result = format(&out, control, args) ? lisp_string(world, buffer, out.length) : LISP_NIL;
    free(buffer);
    return result;
}

static LispValue read_form(LispWorld *world, LispValue args)
{
    LispValue stream = LISP_TRUE;
    if (args != LISP_NIL && (!lisp_take(world, &args, &stream) || args != LISP_NIL)) {
        return lisp_error(world, "program-error: READ expects at most one source");
    }
    char text[LISP_LINE];
    uint32_t length = 0;
    const LispValue *string = lisp_object(world, stream, LISP_STRING);
    if (string == NULL || !lisp_utf8_string(string, text, sizeof(text) - 1u, &length)) {
        return lisp_error(world, "reader-error: invalid or oversized string input");
    }
    text[length] = 0;
    LispValue result;
    return lisp_read(world, text, &result) ? result : LISP_NIL;
}

LispValue lisp_console_op(LispWorld *world, const char *name, LispValue args)
{
    if (strcmp(name, "READ") == 0) {
        return read_form(world, args);
    }
    LispOutput out = {0};
    out.world = world;
    out.strict = true;
    LispValue first, control;
    if (!lisp_take(world, &args, &first)) {
        return lisp_error(world, "program-error: missing console argument");
    }
    if (strcmp(name, "FORMAT") == 0) {
        if (!lisp_take(world, &args, &control) || (first != LISP_TRUE && first != LISP_NIL)) {
            return lisp_error(world, "program-error: invalid format destination or control");
        }
        if (first == LISP_NIL) {
            return lisp_format_string(world, control, args);
        }
        format(&out, control, args);
        return LISP_NIL;
    }
    if (args != LISP_NIL) {
        return lisp_error(world, "program-error: print operation takes one argument");
    }
    bool print = strcmp(name, "PRINT") == 0;
    if (print) {
        lisp_put_scalar(&out, '\n');
    }
    lisp_render(&out, first, strcmp(name, "PRINC") != 0);
    if (print) {
        lisp_put_scalar(&out, ' ');
    }
    return first;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
