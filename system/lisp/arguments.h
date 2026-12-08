/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_ARGUMENTS_H
#define CONS32_LISP_ARGUMENTS_H

#include "execution.h"

typedef enum LispParameterMode { REQUIRED, OPTIONAL, REST, AFTER_REST, KEY } LispParameterMode;

typedef struct LispParameter {
    LispValue name, init, supplied;
} LispParameter;

bool lisp_parameter_marker(LispWorld *, LispValue, LispParameterMode *, bool *);
bool lisp_expand_parameter(LispWorld *, LispValue, LispParameterMode, LispParameter *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
