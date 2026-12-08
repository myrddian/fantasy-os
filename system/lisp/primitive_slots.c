/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "primitive_slots.h"
#include "fixed.h"
#include "structures.h"

bool lisp_fixnum_relation(enum FastPrimitive op, int32_t a, int32_t b)
{
    switch (op) {
    case FAST_LT:
        return a < b;
    case FAST_LE:
        return a <= b;
    case FAST_GT:
        return a > b;
    case FAST_GE:
        return a >= b;
    default:
        return a == b;
    }
}

static bool read_element(LispWorld *world, enum FastPrimitive op, const LispValue *args,
                         LispValue *value)
{
    uint32_t pos = (uint32_t)lisp_number(args[1]);
    uint32_t kind = op == FAST_AREF ? LISP_VECTOR : LISP_BYTES;
    const LispValue *sequence = lisp_object(world, args[0], kind);
    if (sequence == NULL || pos >= sequence[0]) {
        return false;
    }
    if (op == FAST_AREF) {
        *value = sequence[1u + pos];
    } else {
        uint32_t word = sequence[1u + pos / 4u];
        *value = lisp_fixnum((word >> (8u * (pos % 4u))) & 255u);
    }
    return true;
}

static bool read_field(LispWorld *world, const LispValue *args, LispValue *value)
{
    LispValue desc = lisp_struct_descriptor(world, args[0]);
    const LispValue *instance = lisp_object(world, args[1], LISP_STRUCT);
    uint32_t index = args[2] >> 2;
    if (desc == LISP_NIL || instance == NULL || (args[2] & 3u) != 0 ||
        instance[LISP_STRUCT_TAG] != desc || index >= instance[LISP_STRUCT_COUNT]) {
        return false;
    }
    *value = instance[LISP_STRUCT_FIRST + index];
    return true;
}

bool lisp_primitive_slots(LispWorld *world, const LispValue *symbol, const LispFrame *frame,
                          LispValue *result)
{
    enum FastPrimitive op = lisp_cached_primitive(symbol);
    uint32_t count = frame->argument_count;
    const LispValue *args = frame->slots + frame->first_argument;
    LispValue value;
    if (op == FAST_NONE) {
        return false;
    }
    if (count == 2 && op >= FAST_ADD && op <= FAST_NUMEQ && ((args[0] | args[1]) & 3u) == 0) {
        int32_t a = lisp_number(args[0]), b = lisp_number(args[1]);
        if (op == FAST_ADD || op == FAST_SUB) {
            int32_t sum = op == FAST_ADD ? a + b : a - b;
            if (sum < LISP_FIX_MIN || sum > LISP_FIX_MAX) {
                return false;
            }
            value = lisp_fixnum(sum);
        } else {
            bool test = lisp_fixnum_relation(op, a, b);
            value = test ? LISP_TRUE : LISP_NIL;
        }
    } else if (count == 1 && (op == FAST_INC || op == FAST_DEC) && (args[0] & 3u) == 0) {
        int32_t sum = lisp_number(args[0]) + (op == FAST_INC ? 1 : -1);
        if (sum < LISP_FIX_MIN || sum > LISP_FIX_MAX) {
            return false;
        }
        value = lisp_fixnum(sum);
    } else if (count == 2 && (op == FAST_EQ || op == FAST_EQL)) {
        bool equal = op == FAST_EQ ? args[0] == args[1] : lisp_eql(world, args[0], args[1]);
        value = equal ? LISP_TRUE : LISP_NIL;
    } else if (count == 1 && op == FAST_NIL) {
        value = args[0] == LISP_NIL ? LISP_TRUE : LISP_NIL;
    } else if (count == 2 && op == FAST_CONS && lisp_pair_available(world)) {
        value = lisp_cons(world, args[0], args[1]);
    } else if (count == 1 && (op == FAST_CAR || op == FAST_CDR)) {
        LispValue *pair = lisp_pair(world, args[0]);
        if (pair == NULL && args[0] != LISP_NIL) {
            return false;
        }
        value = pair == NULL ? LISP_NIL : pair[op == FAST_CDR ? 1 : 0];
    } else if (count == 2 && (op == FAST_AREF || op == FAST_BYTE_REF) && (args[1] & 3u) == 0) {
        if (!read_element(world, op, args, &value)) {
            return false;
        }
    } else if (count == 1 && op == FAST_LEN) {
        uint32_t length;
        if (!lisp_sequence_length(world, args[0], &length)) {
            return false;
        }
        value = lisp_fixnum((int32_t)length);
    } else if (count == 3 && op == FAST_FIELD) {
        if (!read_field(world, args, &value)) {
            return false;
        }
    } else {
        return false;
    }
    *result = value;
    return true;
}

LispValue lisp_slot_arguments(LispWorld *world, const LispFrame *frame)
{
    if (!lisp_reserve(world, frame->argument_count, 0)) {
        return LISP_NIL;
    }
    LispValue arguments = LISP_NIL;
    uint32_t end = frame->first_argument + frame->argument_count;
    for (uint32_t i = end; i > frame->first_argument; i--) {
        arguments = lisp_cons(world, frame->slots[i - 1u], arguments);
    }
    return arguments;
}

/* An operand or another process may have redefined the function since begin_call. */
bool lisp_apply_interpreted_slots(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    const LispValue *symbol = lisp_object(world, slots[0], LISP_SYMBOL);
    LispValue value;
    if (symbol != NULL && symbol[LISP_SYM_FUNCTION] == LISP_UNBOUND &&
        lisp_primitive_slots(world, symbol, frame, &value)) {
        lisp_return_frame(world, process, value);
        return true;
    }

    LispValue args = lisp_slot_arguments(world, frame);
    if (world->error != NULL) {
        return true;
    }
    lisp_frame_begin(world, frame, FRAME_APPLY, slots[0], args);
    return false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
