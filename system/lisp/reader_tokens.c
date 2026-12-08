/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "reader.h"

static bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool lisp_reader_delimiter(char c)
{
    return c == 0 || space(c) || c == '(' || c == ')' || c == '\'' || c == '"' || c == ';' || c == '`' || c == ',';
}

static uint32_t digit_of(char c)
{
    if (c >= '0' && c <= '9') {
        return (uint32_t)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (uint32_t)(c - 'a') + 10u;
    }
    if (c >= 'A' && c <= 'F') {
        return (uint32_t)(c - 'A') + 10u;
    }
    return 16u;
}

LispValue lisp_reader_integer(Reader *reader, const char *token, uint32_t length, uint32_t radix)
{
    bool negative = token[0] == '-';
    uint32_t start = negative || token[0] == '+' ? 1u : 0u;
    uint32_t limit = negative ? 536870912u : 536870911u;
    uint32_t number = 0;
    if (start == length) {
        return lisp_error(reader->world, "reader-error: expected integer digits");
    }
    for (uint32_t i = start; i < length; i++) {
        uint32_t digit = digit_of(token[i]);
        if (digit >= radix) {
            return lisp_error(reader->world, "reader-error: invalid integer digit");
        }
        if (number > (limit - digit) / radix) {
            return lisp_error(reader->world, "reader-error: fixnum out of range");
        }
        number = radix * number + digit;
    }
    int32_t signed_number = (int32_t)number;
    return lisp_fixnum(negative ? -signed_number : signed_number);
}

uint32_t lisp_reader_scalar_width(Reader *reader)
{
    const char *text = reader->cursor;
    if (*text > 0) {
        return 1;
    }
    uint32_t available = 0, scalar;
    while (available < 4u && text[available] != 0) {
        available++;
    }
    uint32_t width = lisp_utf8_decode(text, available, &scalar);
    if (width == 0) {
        lisp_error(reader->world, "reader-error: expected a UTF-8 scalar");
    }
    return width;
}

static bool take_scalar(Reader *reader, char *token, uint32_t *length, bool fold)
{
    uint32_t width = lisp_reader_scalar_width(reader);
    if (width == 0 || width > LISP_LINE - *length) {
        lisp_error(reader->world, "reader-error: token exceeds the reader limit");
        return false;
    }
    for (uint32_t i = 0; i < width; i++) {
        char c = *reader->cursor++;
        token[(*length)++] = fold && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }
    return true;
}

LispValue lisp_reader_token(Reader *reader)
{
    char token[LISP_LINE];
    uint32_t length = 0;
    bool keyword = *reader->cursor == ':';
    bool quoted = false, bars = false;
    if (keyword) {
        reader->cursor++;
    }
    while (bars || !lisp_reader_delimiter(*reader->cursor)) {
        char c = *reader->cursor;
        if (c == 0) {
            return lisp_error(reader->world, "reader-error: incomplete token");
        }
        if (c == '|') {
            reader->cursor++;
            bars = !bars;
            quoted = true;
        } else if (c == '\\') {
            reader->cursor++;
            if (!take_scalar(reader, token, &length, false)) {
                return LISP_NIL;
            }
            quoted = true;
        } else if (!bars && (c == '#' || c == ':')) {
            return lisp_error(reader->world, "reader-error: unsupported token");
        } else if (!take_scalar(reader, token, &length, !bars)) {
            return LISP_NIL;
        }
    }
    if (keyword) {
        return length != 0 || quoted ? lisp_keyword(reader->world, token, length)
                                    : lisp_error(reader->world, "reader-error: empty keyword");
    }
    if (quoted) {
        return lisp_intern(reader->world, token, length);
    }
    if (length == 0) {
        return lisp_error(reader->world, "reader-error: expected token");
    }
    if (length == 1 && token[0] == '.') {
        return lisp_error(reader->world, "reader-error: misplaced dot");
    }
    uint32_t digits = token[0] == '+' || token[0] == '-' ? 1u : 0u;
    uint32_t first = digits;
    while (digits < length && token[digits] >= '0' && token[digits] <= '9') {
        digits++;
    }
    if (digits > first && digits == length) {
        return lisp_reader_integer(reader, token, length, 10u);
    }
    return lisp_intern(reader->world, token, length);
}

LispValue lisp_reader_string(Reader *reader)
{
    char bytes[LISP_LINE];
    uint32_t length = 0;
    reader->cursor++;
    while (*reader->cursor != '"') {
        if (*reader->cursor == '\\') {
            reader->cursor++;
        }
        if (*reader->cursor == 0) {
            return lisp_error(reader->world, "reader-error: incomplete string");
        }
        if (!take_scalar(reader, bytes, &length, false)) {
            return LISP_NIL;
        }
    }
    reader->cursor++;
    return lisp_string(reader->world, bytes, length);
}

LispValue lisp_reader_character(Reader *reader)
{
    const char *start = reader->cursor;
    if (*start == 0) {
        return lisp_error(reader->world, "reader-error: missing character");
    }
    reader->cursor++;
    if (!lisp_reader_delimiter(*start)) {
        while (!lisp_reader_delimiter(*reader->cursor)) {
            reader->cursor++;
        }
    }
    uint32_t length = (uint32_t)(reader->cursor - start);
    uint32_t scalar;
    if (lisp_utf8_decode(start, length, &scalar) == length) {
        return lisp_char(scalar);
    }
    const char *names[] = {"SPACE", "NEWLINE"};
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t j = 0;
        while (j < length && names[i][j] != 0) {
            char c = start[j];
            if (c >= 'a' && c <= 'z') {
                c -= 'a' - 'A';
            }
            if (c != names[i][j]) {
                break;
            }
            j++;
        }
        if (j == length && names[i][j] == 0) {
            return lisp_char(i == 0 ? ' ' : '\n');
        }
    }
    return lisp_error(reader->world, "reader-error: unknown character");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
