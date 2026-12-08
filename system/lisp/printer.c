/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "output.h"
#include "fixed.h"

static void print_value(LispOutput *out, LispValue value, uint32_t depth, bool readable);

static void print_char(LispOutput *out, LispValue value, bool readable)
{
    uint32_t scalar = value >> 6;
    if (!readable) {
        lisp_put_scalar(out, scalar);
        return;
    }
    lisp_put_text(out, "#\\");
    if (scalar == '\n') {
        lisp_put_text(out, "Newline");
    } else if (scalar == ' ') {
        lisp_put_text(out, "Space");
    } else {
        lisp_put_scalar(out, scalar);
    }
}

static void print_vector(LispOutput *out, const LispValue *vector, uint32_t depth, bool readable)
{
    lisp_put_text(out, "#(");
    for (uint32_t i = 0; i < vector[0] && !out->truncated; i++) {
        if (i != 0) {
            lisp_put_scalar(out, ' ');
        }
        print_value(out, vector[i + 1u], depth + 1u, readable);
    }
    lisp_put_scalar(out, ')');
}

static void print_list(LispOutput *out, LispValue list, uint32_t depth, bool readable)
{
    LispWorld *world = out->world;
    lisp_put_scalar(out, '(');
    bool first = true;
    LispValue value, fast = list, ignored;
    while (!out->truncated && lisp_take(world, &list, &value)) {
        if (!first) {
            lisp_put_scalar(out, ' ');
        }
        print_value(out, value, depth + 1u, readable);
        first = false;
        if (lisp_take(world, &fast, &ignored)) {
            lisp_take(world, &fast, &ignored);
        }
        if (list != LISP_NIL && list == fast && lisp_pair(world, list) != NULL) {
            if (out->strict && readable) {
                lisp_error(world, "print-error: cyclic list");
            }
            lisp_put_text(out, " . #<CYCLE>");
            list = LISP_NIL;
        }
    }
    if (list != LISP_NIL) {
        lisp_put_text(out, " . ");
        print_value(out, list, depth + 1u, readable);
    }
    lisp_put_scalar(out, ')');
}

static bool needs_bars(const LispValue *string)
{
    if (string[0] == 0 || (string[0] == 1 && string[1] == '.')) {
        return true;
    }
    uint32_t first = string[1];
    if (first == '+' || first == '-') {
        first = string[0] > 1 ? string[2] : 0;
    }
    if (first >= '0' && first <= '9') {
        return true;
    }
    for (uint32_t i = 0; i < string[0]; i++) {
        uint32_t c = string[i + 1u];
        if ((c >= 'a' && c <= 'z') || c <= ' ' || c == '(' || c == ')' || c == '"' ||
            c == '\'' || c == '`' || c == ',' || c == ':' || c == ';' || c == '#' ||
            c == '\\' || c == '|') {
            return true;
        }
    }
    return false;
}

static void print_string(LispOutput *out, const LispValue *string, uint32_t quote)
{
    if (quote != 0) {
        lisp_put_scalar(out, (int)quote);
    }
    for (uint32_t i = 0; i < string[0] && !out->truncated; i++) {
        uint32_t c = string[i + 1u];
        if (quote != 0 && (c == quote || c == '\\')) {
            lisp_put_scalar(out, '\\');
        }
        lisp_put_scalar(out, c);
    }
    if (quote != 0) {
        lisp_put_scalar(out, (int)quote);
    }
}

static void print_value(LispOutput *out, LispValue value, uint32_t depth, bool readable)
{
    if (out->truncated) {
        return;
    }
    LispWorld *world = out->world;
    LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    LispValue *string = lisp_object(world, value, LISP_STRING);
    const LispValue *vector = lisp_object(world, value, LISP_VECTOR);
    uint32_t fixed;
    if (value == LISP_NIL) {
        lisp_put_text(out, "NIL");
    } else if (value == LISP_TRUE) {
        lisp_put_scalar(out, 'T');
    } else if ((value & 3u) == 0) {
        lisp_put_number(out, lisp_number(value), 10);
    } else if (lisp_is_char(value)) {
        print_char(out, value, readable);
    } else if (symbol != NULL) {
        if (symbol[LISP_SYM_PACKAGE] == LISP_KEYWORD_PACKAGE) {
            lisp_put_scalar(out, ':');
        } else if (symbol[LISP_SYM_PACKAGE] == 0) {
            lisp_put_text(out, "#:");
        }
        const LispValue *name = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
        print_string(out, name, readable && needs_bars(name) ? '|' : 0);
    } else if (string != NULL) {
        print_string(out, string, readable ? '"' : 0);
    } else if (lisp_pair(world, value) != NULL && depth < LISP_DEPTH) {
        print_list(out, value, depth, readable);
    } else if (vector != NULL && depth < LISP_DEPTH) {
        print_vector(out, vector, depth, readable);
    } else {
        if (out->strict && readable) {
            lisp_error(world, "print-error: value has no readable literal");
            return;
        }
        if (lisp_fixed_read(world, value, &fixed)) {
            lisp_put_text(out, "#<FIXED ");
            lisp_put_number(out, (int32_t)fixed, 10);
            lisp_put_text(out, "/65536>");
        } else if (lisp_object(world, value, LISP_BYTES) != NULL) {
            lisp_put_text(out, "#<BYTE-VECTOR>");
#ifdef LISP_DEVICE_BRIDGE
        } else if (lisp_object(world, value, LISP_DEVICE_HANDLE) != NULL) {
            lisp_put_text(out, "#<DEVICE-HANDLE>");
#endif
        } else if (lisp_object(world, value, LISP_CLOSURE) != NULL ||
                   lisp_object(world, value, LISP_BUILTIN) != NULL) {
            lisp_put_text(out, "#<FUNCTION>");
        } else {
            lisp_put_text(out, "#<OBJECT>");
        }
    }
}

void lisp_render(LispOutput *out, LispValue value, bool readable)
{
    print_value(out, value, 0, readable);
}

uint32_t lisp_render_preview(LispWorld *world, LispValue value, bool readable, char *bytes,
                             uint32_t capacity, bool *truncated)
{
    LispOutput out = {.world = world, .bytes = bytes, .capacity = capacity, .preview = true};
    lisp_render(&out, value, readable);
    *truncated = out.truncated;
    return out.length;
}

void lisp_print(LispWorld *world, LispValue value)
{
    LispOutput out = {0};
    out.world = world;
    lisp_render(&out, value, true);
}

void lisp_print_aesthetic(LispWorld *world, LispValue value)
{
    LispOutput out = {0};
    out.world = world;
    lisp_render(&out, value, false);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
