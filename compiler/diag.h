/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_DIAG_H
#define CONS32_COMPILER_DIAG_H

/*
 * Reports "file:line:col: error: message" through sys_diag. A NULL file or a line of 0 drops the
 * position, giving "cons32cc: error: message" for command-line problems. The format supports
 * %s, %d, %u, %x, %c and %%. After DIAG_MAX_ERRORS errors the compiler says so and exits with 1.
 */
#include <stdarg.h>

#define DIAG_MAX_ERRORS 20

void diag_error(const char *file, int line, int col, const char *fmt, ...);
void diag_verror(const char *file, int line, int col, const char *fmt, va_list args);

/* Reports an informational diagnostic without incrementing the error count. */
void diag_note(const char *file, int line, int col, const char *fmt, ...);

/* The number of errors reported so far. */
int diag_count(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
