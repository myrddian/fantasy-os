/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_HASH_H
#define CONS32_LISP_HASH_H

#include "lisp.h"

enum LispHashTest { LISP_HASH_EQ, LISP_HASH_EQL, LISP_HASH_EQUAL };

enum LispHashField {
    LISP_HASH_TEST, LISP_HASH_COUNT, LISP_HASH_HEAD, LISP_HASH_TAIL,
    LISP_HASH_BUCKETS, LISP_HASH_FIELDS
};

bool lisp_hash_initialize(LispWorld *, LispValue *, uint32_t test);
bool lisp_hash_restore_entry(LispWorld *, LispValue *, LispValue key, LispValue item);
bool lisp_hash_key(LispWorld *, uint32_t test, LispValue, uint32_t *);
LispValue lisp_hash_op(LispWorld *, const char *, LispValue);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
