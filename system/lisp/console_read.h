/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_CONSOLE_READ_H
#define CONS32_LISP_CONSOLE_READ_H

#include "execution.h"

void lisp_read_primitive(LispWorld *, LispProcess *, LispFrame *, LispValue args);
void lisp_read_step(LispWorld *, LispProcess *, LispFrame *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
