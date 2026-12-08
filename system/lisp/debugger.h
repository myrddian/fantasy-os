#ifndef CONS32_LISP_DEBUGGER_H
#define CONS32_LISP_DEBUGGER_H

#include "execution.h"

void lisp_debug_break(LispWorld *, LispProcess *, bool (*read_line)(char *));

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
