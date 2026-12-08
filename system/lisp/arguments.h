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
