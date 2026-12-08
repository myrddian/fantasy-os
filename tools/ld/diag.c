/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "ld.h"

#include "sys.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* The messages of ld and its allocation, which ends the link when memory runs out. */

void ld_error(Link *l, const char *first, ...)
{
    Buffer message;
    const char *part;
    va_list ap;

    buf_init(&message);
    buf_puts(&message, "ld: ");
    va_start(ap, first);
    for (part = first; part != NULL; part = va_arg(ap, const char *)) {
        buf_puts(&message, part);
    }
    va_end(ap);
    buf_putc(&message, '\n');
    sys_diag(message.data);
    buf_free(&message);
    l->errors++;
}

void *ld_alloc(size_t count, size_t size)
{
    size_t total;
    void *p;

    if (count == 0) {
        count = 1;
    }
    total = count * size;
    p = total / count == size ? malloc(total) : NULL;
    if (p == NULL) {
        buf_out_of_memory();
    }
    memset(p, 0, total);
    return p;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
