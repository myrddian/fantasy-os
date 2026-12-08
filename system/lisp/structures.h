/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_STRUCTURES_H
#define CONS32_LISP_STRUCTURES_H

#include "lisp.h"

enum LispStructField { LISP_STRUCT_TAG, LISP_STRUCT_COUNT, LISP_STRUCT_FIRST };
enum LispDescriptorField { LISP_TYPE_NAME, LISP_TYPE_SLOTS, LISP_TYPE_DEFAULTS, LISP_TYPE_FIELDS };

LispValue lisp_struct_op(LispWorld *, const char *, LispValue);
LispValue lisp_struct_descriptor(LispWorld *, LispValue);
LispValue lisp_method_publish(LispWorld *, const char *, LispValue);
LispValue lisp_method_resolve(LispWorld *, LispValue closure, LispValue arguments);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
