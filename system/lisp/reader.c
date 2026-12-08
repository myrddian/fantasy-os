/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reader.h"
#include "source.h"

static LispValue read_form(Reader *reader, uint32_t depth);

static bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static void skip_space(Reader *reader)
{
    for (;;) {
        while (space(*reader->cursor)) {
            reader->cursor++;
        }
        if (*reader->cursor != ';') {
            return;
        }
        while (*reader->cursor != 0 && *reader->cursor != '\n') {
            uint32_t width = lisp_reader_scalar_width(reader);
            if (width == 0) {
                return;
            }
            reader->cursor += width;
        }
    }
}

static void record_pair(Reader *reader, LispValue pair, const char *start)
{
    if (reader->trace && reader->trace->pair) {
        reader->trace->pair(reader->trace->data, pair, start);
    }
}

static void fault_at(Reader *reader, const char *at)
{
    if (reader->trace && !reader->trace->fault) {
        reader->trace->fault = at;
    }
}

static LispValue list_body(Reader *reader, uint32_t depth, LispValue *head)
{
    LispWorld *world = reader->world;
    LispValue *tail = head;
    reader->cursor++;
    skip_space(reader);
    while (*reader->cursor != ')') {
        if (*reader->cursor == 0) {
            return lisp_error(world, "reader-error: incomplete list");
        }
        if (*reader->cursor == '.' && lisp_reader_delimiter(reader->cursor[1])) {
            if (*head == LISP_NIL) {
                fault_at(reader, reader->cursor);
                return lisp_error(world, "reader-error: misplaced dot");
            }
            reader->cursor++;
            lisp_store(reader->world, tail, read_form(reader, depth + 1u));
            skip_space(reader);
            if (*reader->cursor != ')') {
                fault_at(reader, reader->cursor);
                return lisp_error(world, "reader-error: expected closing parenthesis");
            }
            break;
        }
        const char *item_start = reader->cursor;
        LispValue item = read_form(reader, depth + 1u);
        if (world->error != NULL) {
            return LISP_NIL;
        }
        lisp_store(reader->world, tail, lisp_cons(world, item, LISP_NIL));
        if (world->error != NULL) {
            return LISP_NIL;
        }
        record_pair(reader, *tail, item_start);
        tail = lisp_pair(world, *tail) + 1;
        skip_space(reader);
    }
    reader->cursor++;
    return *head;
}

static LispValue read_list(Reader *reader, uint32_t depth)
{
    LispWorld *world = reader->world;
    uint32_t mark = lisp_root_mark(world);
    LispValue head = LISP_NIL;
    if (!lisp_root_push(world, &head, 1)) {
        return LISP_NIL;
    }
    LispValue value = list_body(reader, depth, &head);
    lisp_root_restore(world, mark);
    return value;
}

static LispValue read_prefixed(Reader *reader, uint32_t depth, const char *name)
{
    LispWorld *world = reader->world;
    uint32_t mark = lisp_root_mark(world);
    LispValue parts[2] = {LISP_NIL, LISP_NIL};
    if (!lisp_root_push(world, parts, 2)) {
        return LISP_NIL;
    }
    parts[0] = read_form(reader, depth + 1u);
    if (world->error == NULL) {
        uint32_t length = 0;
        while (name[length] != 0) {
            length++;
        }
        parts[1] = lisp_intern(world, name, length);
    }
    LispValue result = LISP_NIL;
    if (world->error == NULL && lisp_reserve(world, 2, 0)) {
        result = lisp_cons(world, parts[1], lisp_cons(world, parts[0], LISP_NIL));
    }
    lisp_root_restore(world, mark);
    return result;
}

static LispValue read_dispatch(Reader *reader, uint32_t depth)
{
    reader->cursor++;
    char dispatch = *reader->cursor;
    if (dispatch == '(') {
        LispValue values = read_list(reader, depth);
        return reader->world->error == NULL ? lisp_vector(reader->world, values) : LISP_NIL;
    }
    if (dispatch == '\\') {
        reader->cursor++;
        return lisp_reader_character(reader);
    }
    if (dispatch == '\'') {
        reader->cursor++;
        return read_prefixed(reader, depth, "FUNCTION");
    }
    if (dispatch == 'x' || dispatch == 'X') {
        reader->cursor++;
        const char *start = reader->cursor;
        while (!lisp_reader_delimiter(*reader->cursor)) {
            reader->cursor++;
        }
        return lisp_reader_integer(reader, start, (uint32_t)(reader->cursor - start), 16u);
    }
    return lisp_error(reader->world, "reader-error: unsupported dispatch syntax");
}

static LispValue read_token_or_list(Reader *reader, uint32_t depth)
{
    if (reader->world->error != NULL) {
        return LISP_NIL;
    }
    if (depth == LISP_DEPTH) {
        return lisp_error(reader->world, "storage-condition: reader nesting limit");
    }
    switch (*reader->cursor) {
    case '(':
        return read_list(reader, depth);
    case '\'':
        reader->cursor++;
        return read_prefixed(reader, depth, "QUOTE");
    case '`':
        reader->cursor++;
        return read_prefixed(reader, depth, "QUASIQUOTE");
    case ',':
        reader->cursor++;
        if (*reader->cursor == '@') {
            reader->cursor++;
            return read_prefixed(reader, depth, "UNQUOTE-SPLICING");
        }
        return read_prefixed(reader, depth, "UNQUOTE");
    case '#':
        return read_dispatch(reader, depth);
    case '"':
        return lisp_reader_string(reader);
    case 0:
    case ')':
        return lisp_error(reader->world, "reader-error: expected a form");
    default:
        return lisp_reader_token(reader);
    }
}

static LispValue read_form(Reader *reader, uint32_t depth)
{
    skip_space(reader);
    const char *start = reader->cursor;
    LispValue result = read_token_or_list(reader, depth);
    if (reader->world->error) {
        fault_at(reader, start);
    } else if (reader->trace && (*start == '\'' || *start == '`' || *start == ',' ||
                                 (*start == '#' && start[1] == '\''))) {
        record_pair(reader, result, start);
    }
    return result;
}

bool lisp_read_traced(LispWorld *world, const char **source, LispValue *value, const char **start,
                      LispReadTrace *trace)
{
    Reader reader = {world, *source, trace};
    if (trace) {
        trace->fault = NULL;
    }
    skip_space(&reader);
    if (start != NULL) {
        *start = reader.cursor;
    }
    if (*reader.cursor == 0 || world->error != NULL) {
        *source = reader.cursor;
        *value = LISP_EOF;
        return false;
    }
    *value = read_form(&reader, 0);
    *source = reader.cursor;
    return world->error == NULL;
}

bool lisp_read_located(LispWorld *world, const char **source, LispValue *value, const char **start)
{
    return lisp_read_traced(world, source, value, start, NULL);
}

bool lisp_read_next(LispWorld *world, const char **source, LispValue *value)
{
    return lisp_read_located(world, source, value, NULL);
}

bool lisp_read(LispWorld *world, const char *source, LispValue *value)
{
    if (!lisp_read_next(world, &source, value)) {
        return false;
    }
    Reader reader = {world, source, NULL};
    skip_space(&reader);
    if (*reader.cursor != 0) {
        lisp_error(world, "reader-error: expected one form");
    }
    return world->error == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
