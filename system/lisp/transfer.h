/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_TRANSFER_H
#define CONS32_LISP_TRANSFER_H

#include "execution.h"

bool lisp_control_named(LispWorld *, LispValue);
void lisp_control_step(LispWorld *, LispProcess *, LispFrame *);
enum LispTransferMode { LISP_TRANSFER_RETURN = 1, LISP_TRANSFER_GO = 2 };

void lisp_begin_transfer(LispWorld *, LispProcess *, LispFrame *, uint32_t,
                         LispValue primary, LispValue values);
void lisp_mark_cleanup(LispWorld *, LispFrame *, LispValue forms, LispValue environment);
void lisp_mark_cleanup_function(LispWorld *, LispFrame *, LispValue function);
void lisp_clear_cleanup(LispWorld *, LispFrame *);
void lisp_transfer_step(LispWorld *, LispProcess *);
void lisp_cleanup_step(LispWorld *, LispProcess *, LispFrame *);

LispValue lisp_control_token(LispWorld *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
