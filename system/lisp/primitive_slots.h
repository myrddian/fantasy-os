/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_PRIMITIVE_SLOTS_H
#define CONS32_LISP_PRIMITIVE_SLOTS_H

#include "execution.h"

enum FastPrimitive {
    FAST_NONE,
    FAST_ADD,
    FAST_SUB,
    FAST_LT,
    FAST_LE,
    FAST_GT,
    FAST_GE,
    FAST_NUMEQ,
    FAST_INC,
    FAST_DEC,
    FAST_EQ,
    FAST_EQL,
    FAST_NIL,
    FAST_CAR,
    FAST_CDR,
    FAST_CONS,
    FAST_LEN,
    FAST_FIELD,
    FAST_AREF,
    FAST_BYTE_REF
};

enum FastPrimitive lisp_cached_primitive(const LispValue *symbol);
bool lisp_primitive_slots(LispWorld *, const LispValue *, const LispFrame *, LispValue *);
bool lisp_apply_interpreted_slots(LispWorld *, LispProcess *, LispFrame *);
LispValue lisp_slot_arguments(LispWorld *, const LispFrame *);
bool lisp_sequence_length(LispWorld *, LispValue, uint32_t *);
bool lisp_fixnum_relation(enum FastPrimitive, int32_t, int32_t);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
