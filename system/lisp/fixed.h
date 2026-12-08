#ifndef CONS32_LISP_FIXED_H
#define CONS32_LISP_FIXED_H

#include "lisp.h"

LispValue lisp_fixed_op(LispWorld *, const char *, LispValue);
bool lisp_fixed_read(LispWorld *, LispValue, uint32_t *);
LispValue lisp_fixed_box(LispWorld *, uint32_t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
