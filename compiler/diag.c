/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "diag.h"

#include "sys.h"

#include <stdarg.h>

#define LINE_CAPACITY 512u

static int error_count;

typedef struct Line {
    char text[LINE_CAPACITY];
    size_t length;
} Line;

static void put_char(Line *line, char c)
{
    if (line->length < LINE_CAPACITY - 1u) {
        line->text[line->length] = c;
        line->length++;
    }
}

static void put_string(Line *line, const char *s)
{
    while (*s != '\0') {
        put_char(line, *s);
        s++;
    }
}

static void put_number(Line *line, unsigned int value, unsigned int base, int negative)
{
    char digits[12];
    int count = 0;

    do {
        digits[count] = "0123456789abcdef"[value % base];
        count++;
        value /= base;
    } while (value != 0);
    if (negative) {
        put_char(line, '-');
    }
    while (count > 0) {
        count--;
        put_char(line, digits[count]);
    }
}

static void put_signed(Line *line, int value)
{
    if (value < 0) {
        put_number(line, 0u - (unsigned int)value, 10u, 1);
    } else {
        put_number(line, (unsigned int)value, 10u, 0);
    }
}

static void put_formatted(Line *line, const char *fmt, va_list args)
{
    for (; *fmt != '\0'; fmt++) {
        if (*fmt != '%' || fmt[1] == '\0') {
            put_char(line, *fmt);
            continue;
        }
        fmt++;
        switch (*fmt) {
        case 's': put_string(line, va_arg(args, const char *)); break;
        case 'd': put_signed(line, va_arg(args, int)); break;
        case 'u': put_number(line, va_arg(args, unsigned int), 10u, 0); break;
        case 'x': put_number(line, va_arg(args, unsigned int), 16u, 0); break;
        case 'c': put_char(line, (char)va_arg(args, int)); break;
        default: put_char(line, *fmt); break;
        }
    }
}

static void put_position(Line *line, const char *file, int line_number, int col)
{
    if (file == NULL || line_number <= 0) {
        put_string(line, file == NULL ? "cons32cc" : file);
        put_string(line, ": ");
        return;
    }
    put_string(line, file);
    put_char(line, ':');
    put_signed(line, line_number);
    put_char(line, ':');
    put_signed(line, col);
    put_string(line, ": ");
}

void diag_error(const char *file, int line, int col, const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    diag_verror(file, line, col, fmt, args);
    va_end(args);
}

void diag_verror(const char *file, int line, int col, const char *fmt, va_list args)
{
    Line out;

    out.length = 0;
    put_position(&out, file, line, col);
    put_string(&out, "error: ");
    put_formatted(&out, fmt, args);
    put_char(&out, '\n');
    out.text[out.length] = '\0';
    sys_diag(out.text);
    error_count++;
    if (error_count >= DIAG_MAX_ERRORS) {
        sys_diag("cons32cc: error: too many errors, stopping\n");
        sys_exit(1);
    }
}

void diag_note(const char *file, int line, int col, const char *fmt, ...)
{
    Line out;
    va_list args;

    out.length = 0;
    put_position(&out, file, line, col);
    va_start(args, fmt);
    put_formatted(&out, fmt, args);
    va_end(args);
    put_char(&out, '\n');
    out.text[out.length] = '\0';
    sys_diag(out.text);
}

int diag_count(void)
{
    return error_count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
