#ifndef CONS32_LISP_DEMO_START_H
#define CONS32_LISP_DEMO_START_H

#include "module.h"

bool lisp_demo_libraries(LispWorld *);
bool lisp_demo_load(LispWorld *, const char *module);
bool lisp_demo_call(LispWorld *, const char *form);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
