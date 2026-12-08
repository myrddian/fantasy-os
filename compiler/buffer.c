/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "buffer.h"

#include "sys.h"

#include <stdlib.h>
#include <string.h>

#define FIRST_CAPACITY 64u

const char *buf_tool_name = "cons32cc";

void buf_out_of_memory(void)
{
    sys_diag(buf_tool_name);
    sys_diag(": error: out of memory\n");
    sys_exit(1);
    abort();
}

void buf_init(Buffer *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static void reserve(Buffer *b, size_t extra)
{
    size_t want = b->len + extra + 1u;
    size_t cap = b->cap == 0 ? FIRST_CAPACITY : b->cap;
    char *grown;

    if (want <= b->cap) {
        return;
    }
    while (cap < want) {
        cap *= 2u;
    }
    grown = realloc(b->data, cap);
    if (grown == NULL) {
        buf_out_of_memory();
        return;
    }
    b->data = grown;
    b->cap = cap;
}

void buf_reserve(Buffer *b, size_t extra)
{
    size_t want = b->len + extra + 1u;
    char *grown;

    if (want < b->len) {
        buf_out_of_memory();
        return;
    }
    if (want <= b->cap) {
        return;
    }
    grown = realloc(b->data, want);
    if (grown == NULL) {
        buf_out_of_memory();
        return;
    }
    b->data = grown;
    b->cap = want;
    b->data[b->len] = '\0';
}

void buf_put(Buffer *b, const void *bytes, size_t size)
{
    reserve(b, size);
    if (size != 0) {
        memcpy(b->data + b->len, bytes, size);
    }
    b->len += size;
    b->data[b->len] = '\0';
}

void buf_putc(Buffer *b, char c)
{
    buf_put(b, &c, 1u);
}

void buf_puts(Buffer *b, const char *s)
{
    buf_put(b, s, strlen(s));
}

void buf_free(Buffer *b)
{
    free(b->data);
    buf_init(b);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
