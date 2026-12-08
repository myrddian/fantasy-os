/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_BUFFER_H
#define CONS32_COMPILER_BUFFER_H

#include <stddef.h>

/* A growable byte buffer on the heap. data stays NUL-terminated after every append. */
typedef struct Buffer {
    char *data;
    size_t len;
    size_t cap;
} Buffer;

/* The name of the running tool, which the out-of-memory message starts with. Each tool's main
 * sets it: "cons32cc" or "ld". */
extern const char *buf_tool_name;

/* Writes "TOOL: error: out of memory" and ends the program with status 1. */
void buf_out_of_memory(void);

void buf_init(Buffer *b);
/* Makes room for extra more bytes in one allocation of exactly that size, so that appends up to
 * that much never move the data. Appends past it grow the buffer by doubling, as before. */
void buf_reserve(Buffer *b, size_t extra);
void buf_put(Buffer *b, const void *bytes, size_t size);
void buf_putc(Buffer *b, char c);
void buf_puts(Buffer *b, const char *s);
void buf_free(Buffer *b);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
