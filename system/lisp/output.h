/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_OUTPUT_H
#define CONS32_LISP_OUTPUT_H

#include "lisp.h"

typedef struct LispOutput {
    LispWorld *world;
    char *bytes;
    uint32_t capacity, length;
    bool strict, preview, truncated;
} LispOutput;

void lisp_put_scalar(LispOutput *, uint32_t scalar);
void lisp_put_text(LispOutput *, const char *);
void lisp_put_unsigned(LispOutput *, uint32_t, uint32_t base);
void lisp_put_number(LispOutput *, int32_t, uint32_t base);
void lisp_render(LispOutput *, LispValue, bool readable);
uint32_t lisp_render_preview(LispWorld *, LispValue, bool readable, char *, uint32_t, bool *truncated);
LispValue lisp_console_op(LispWorld *, const char *, LispValue);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
