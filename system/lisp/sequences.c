/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

#include <string.h>

#define MAX_SEQUENCE_WORDS (LISP_OBJECT_PAGES * 1024u - 3u)

static LispValue allocate_sequence(LispWorld *world, uint32_t kind, uint32_t length)
{
    uint32_t words = kind == LISP_BYTES ? (length + 3u) / 4u : length;
    if (words > MAX_SEQUENCE_WORDS) {
        return lisp_error(world, "storage-condition: sequence is too large");
    }
    LispValue value = lisp_alloc(world, kind, words + 1u);
    LispValue *sequence = lisp_object(world, value, kind);
    if (sequence == NULL) {
        return LISP_NIL;
    }
    sequence[0] = length;
    if (kind == LISP_VECTOR) {
        for (uint32_t i = 0; i < length; i++) {
            sequence[i + 1u] = LISP_NIL;
        }
    }
    return value;
}

LispValue lisp_vector(LispWorld *world, LispValue elements)
{
    uint32_t count;
    if (!lisp_list_length(world, elements, &count)) {
        return lisp_error(world, "type-error: vector requires a proper list");
    }
    LispValue value = allocate_sequence(world, LISP_VECTOR, count);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    LispValue *vector = lisp_object(world, value, LISP_VECTOR);
    for (uint32_t i = 0; i < count; i++) {
        lisp_take(world, &elements, &vector[i + 1u]);
    }
    return value;
}

static LispValue make_sequence(LispWorld *world, LispValue value, uint32_t kind)
{
    if ((value & 3u) != 0) {
        return lisp_error(world, "type-error: expected a fixnum sequence size");
    }
    int32_t count = lisp_number(value);
    if (count < 0) {
        return lisp_error(world, "index-error: negative sequence size");
    }
    return allocate_sequence(world, kind, (uint32_t)count);
}

static LispValue sequence_ref(LispWorld *world, uint32_t kind, LispValue value, LispValue index,
                              bool writing, LispValue item)
{
    LispValue *sequence = lisp_object(world, value, kind);
    if (sequence == NULL || (index & 3u) != 0) {
        return lisp_error(world, "type-error: wrong sequence or index type");
    }
    int32_t offset = lisp_number(index);
    if (offset < 0 || (uint32_t)offset >= sequence[0]) {
        return lisp_error(world, "index-error: sequence index is out of range");
    }
    uint32_t pos = (uint32_t)offset;
    if (kind == LISP_STRING) {
        if (writing) {
            if (!lisp_is_char(item)) {
                return lisp_error(world, "type-error: expected a character");
            }
            sequence[pos + 1u] = item >> 6;
        }
        return lisp_char(sequence[pos + 1u]);
    }
    if (kind == LISP_VECTOR) {
        if (writing) {
            lisp_store(world, &sequence[pos + 1u], item);
        }
        return sequence[pos + 1u];
    }

    uint32_t *word = &sequence[1u + pos / 4u];
    uint32_t shift = 8u * (pos % 4u);
    if (!writing) {
        return lisp_fixnum((int32_t)((*word >> shift) & 255u));
    }
    if ((item & 3u) != 0 || lisp_number(item) < 0 || lisp_number(item) > 255) {
        return lisp_error(world, "type-error: expected a byte value");
    }
    *word = (*word & ~(255u << shift)) | ((uint32_t)lisp_number(item) << shift);
    return item;
}

static LispValue symbol_name(LispWorld *world, LispValue value)
{
    if (value == LISP_NIL) {
        return lisp_string(world, "NIL", 3);
    }
    if (value == LISP_TRUE) {
        return lisp_string(world, "T", 1);
    }
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    if (symbol == NULL) {
        return lisp_error(world, "type-error: expected a symbol");
    }
    const LispValue *name = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    LispValue copy = lisp_alloc(world, LISP_STRING, name[0] + 1u);
    LispValue *destination = lisp_object(world, copy, LISP_STRING);
    if (destination != NULL) {
        memcpy(destination, name, (name[0] + 1u) * sizeof(*name));
    }
    return copy;
}

static LispValue intern_string(LispWorld *world, LispValue value)
{
    const LispValue *string = lisp_object(world, value, LISP_STRING);
    char bytes[LISP_LINE];
    uint32_t length;
    if (string == NULL || !lisp_utf8_string(string, bytes, sizeof(bytes), &length)) {
        return lisp_error(world, "type-error: expected a short symbol name string");
    }
    return lisp_intern(world, bytes, length);
}

static LispValue sequence_single(LispWorld *world, const char *name, LispValue value)
{
    if (name[0] == 'M') {
        uint32_t kind = LISP_BYTES;
        if (strcmp(name, "MAKE-ARRAY") == 0) {
            kind = LISP_VECTOR;
        } else if (strcmp(name, "MAKE-STRING") == 0) {
            kind = LISP_STRING;
        }
        return make_sequence(world, value, kind);
    }
    if (name[0] == 'S') {
        return symbol_name(world, value);
    }
    if (name[0] == 'I') {
        return intern_string(world, value);
    }
    if (name[1] == 'H') {
        return lisp_is_char(value) ? lisp_fixnum((int32_t)(value >> 6))
                                   : lisp_error(world, "type-error: expected a character");
    }
    if ((value & 3u) != 0 || lisp_number(value) < 0 || lisp_number(value) > 0x10ffff) {
        return lisp_error(world, "type-error: expected a Unicode scalar fixnum");
    }
    LispValue scalar = lisp_char((uint32_t)lisp_number(value));
    return lisp_is_char(scalar) ? scalar
                                : lisp_error(world, "type-error: expected a Unicode scalar");
}

LispValue lisp_sequence_op(LispWorld *world, const char *name, LispValue arguments)
{
    if (name[0] == 'V') {
        return lisp_vector(world, arguments);
    }
    if (name[0] == 'G') {
        LispValue prefix = LISP_NIL;
        if (arguments != LISP_NIL &&
            (!lisp_take(world, &arguments, &prefix) || arguments != LISP_NIL)) {
            return lisp_error(world, "program-error: GENSYM takes at most one argument");
        }
        return lisp_gensym(world, prefix);
    }
    bool writing = name[0] == '%';
    bool accessing = writing || name[0] == 'A' || name[0] == 'B' || strcmp(name, "CHAR") == 0;
    LispValue value, index = LISP_NIL, item = LISP_NIL;
    if (!lisp_take(world, &arguments, &value) ||
        (accessing && !lisp_take(world, &arguments, &index)) ||
        (writing && !lisp_take(world, &arguments, &item)) || arguments != LISP_NIL) {
        return lisp_error(world, "program-error: incorrect sequence primitive arity");
    }
    if (!accessing) {
        return sequence_single(world, name, value);
    }
    uint32_t kind = LISP_VECTOR;
    if (name[0] == 'B' || (writing && name[1] == 'B')) {
        kind = LISP_BYTES;
    } else if (name[0] == 'C' || (writing && name[1] == 'C')) {
        kind = LISP_STRING;
    }
    return sequence_ref(world, kind, value, index, writing, item);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
