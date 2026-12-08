/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_FIXED_H
#define CONS32_LISP_FIXED_H

#include "lisp.h"

LispValue lisp_fixed_op(LispWorld *, const char *, LispValue);
bool lisp_fixed_read(LispWorld *, LispValue, uint32_t *);
LispValue lisp_fixed_box(LispWorld *, uint32_t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
