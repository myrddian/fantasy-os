/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_CONDITION_H
#define CONS32_LISP_CONDITION_H

#include "execution.h"

enum LispConditionField { CONDITION_KIND, CONDITION_REPORT, CONDITION_FIELDS };
enum LispConditionMode { SIGNAL_NOTICE, SIGNAL_ERROR, SIGNAL_WARNING };
enum LispScopeMode { SCOPE_HANDLER_BIND, SCOPE_HANDLER_CASE, SCOPE_RESTART };
enum LispConditionTransfer {
    TRANSFER_HANDLER = 16, TRANSFER_RESTART, TRANSFER_MUFFLE, TRANSFER_ABORT, TRANSFER_RETRY
};

typedef void (*LispDebugger)(LispWorld *, LispProcess *);

void lisp_condition_start(LispWorld *);
LispValue lisp_condition_new(LispWorld *, LispValue kind, LispValue report, LispValue fields);
LispValue lisp_condition_from_error(LispWorld *, const char *);
bool lisp_condition_matches(LispWorld *, LispValue condition, LispValue kind);
void lisp_condition_report(LispWorld *, LispValue condition);
bool lisp_condition_primitive(LispWorld *, LispProcess *, LispFrame *, LispValue, LispValue);
bool lisp_condition_named(LispWorld *, LispValue);
LispValue lisp_condition_op(LispWorld *, const char *, LispValue);
void lisp_condition_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_condition_error(LispWorld *, LispProcess *);
void lisp_condition_begin(LispWorld *, LispFrame *, LispValue, uint32_t, const char *);
LispValue lisp_format_string(LispWorld *, LispValue, LispValue);
void lisp_print_aesthetic(LispWorld *, LispValue);

void lisp_scope_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_scope_primitive(LispWorld *, LispFrame *, uint32_t, LispValue);
bool lisp_scope_inactive(const LispFrame *, const LispFrame *);
bool lisp_restart_invoke(LispWorld *, LispProcess *, LispValue name, LispValue args);
void lisp_condition_abort(LispWorld *, LispProcess *, const char *);
bool lisp_condition_retry(LispWorld *, LispProcess *, LispValue);
bool lisp_condition_retry_available(LispWorld *, const LispProcess *);
bool lisp_can_retry_signal(LispWorld *, const LispFrame *);


#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
