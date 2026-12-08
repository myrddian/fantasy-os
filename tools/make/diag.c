/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "make.h"

#include "sys.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* make's messages and output, and its allocation, which ends make when memory runs out. */

void make_fail(const Make *m, const char *first, ...)
{
    Buffer message;
    const char *part;
    va_list ap;

    buf_init(&message);
    buf_puts(&message, "make: ");
    if (m != NULL) {
        buf_puts(&message, m->file);
        if (m->line > 0) {
            char number[12];

            make_decimal(m->line, number);
            buf_putc(&message, ':');
            buf_puts(&message, number);
        }
        buf_puts(&message, ": ");
    }
    va_start(ap, first);
    for (part = first; part != NULL; part = va_arg(ap, const char *)) {
        buf_puts(&message, part);
    }
    va_end(ap);
    buf_putc(&message, '\n');
    sys_diag(message.data);
    buf_free(&message);
    sys_exit(1);
    abort();
}

void make_print(const char *text)
{
    sys_write_file("-", text, strlen(text));
}

void *make_alloc(size_t size)
{
    void *p = malloc(size == 0 ? 1u : size);

    if (p == NULL) {
        buf_out_of_memory();
    }
    return p;
}

char *make_copy(const char *text, size_t length)
{
    char *copy = make_alloc(length + 1u);

    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

void make_decimal(int n, char *out)
{
    char digits[12];
    unsigned int value = n < 0 ? 0u - (unsigned int)n : (unsigned int)n;
    int count = 0;
    int used = 0;

    do {
        digits[count] = (char)('0' + value % 10u);
        count++;
        value /= 10u;
    } while (value != 0);
    if (n < 0) {
        out[used] = '-';
        used++;
    }
    while (count > 0) {
        count--;
        out[used] = digits[count];
        used++;
    }
    out[used] = '\0';
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
