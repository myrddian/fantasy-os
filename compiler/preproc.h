/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PREPROC_H
#define CONS32_COMPILER_PREPROC_H

#include "buffer.h"
#include "token.h"

/*
 * Preprocesses one translation unit (C99 translation phases 1 to 6): the result has macros
 * replaced, directives carried out, constants valued and adjacent string literals joined. isa is
 * the native ISA version of the image, the value of the predefined macro __CONS32_ISA__.
 * keep_frames predefines __CONS32_FRAMES__ when physical frames are requested.
 * include_dirs is a NULL-terminated list searched for <name> and, after the including file's
 * directory, for "name". Errors go through diag_error; the caller checks diag_count(). The
 * list stays valid until the compiler exits.
 */
TokenList *preprocess(const char *path, Dialect d, const char **include_dirs,
                      int isa, int keep_frames);

/* Appends the -E text of list: tokens from one reading of a source line share an output line,
 * separated by single spaces, and every output line ends with a newline. A line read twice, as
 * by two #includes of one file, gives two output lines. Lines without tokens are left out and
 * no #line markers are written. A token from a macro expansion counts as being on the line of
 * the macro's name. */
void preproc_print(const TokenList *list, Buffer *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
