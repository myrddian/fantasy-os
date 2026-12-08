/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_READER_H
#define CONS32_LISP_READER_H

#include "source.h"

typedef struct Reader {
    LispWorld *world;
    const char *cursor;
    LispReadTrace *trace;
} Reader;

bool lisp_reader_delimiter(char c);
uint32_t lisp_reader_scalar_width(Reader *);
LispValue lisp_reader_integer(Reader *reader, const char *token, uint32_t length, uint32_t radix);
LispValue lisp_reader_token(Reader *reader);
LispValue lisp_reader_string(Reader *reader);
LispValue lisp_reader_character(Reader *reader);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
