/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "primitive_slots.h"
#include "heap.h"

#include <string.h>

static LispValue field(LispWorld *world, LispValue value, uint32_t index)
{
    if (value == LISP_NIL) {
        return LISP_NIL;
    }
    const LispValue *pair = lisp_pair(world, value);
    return pair == NULL ? lisp_error(world, "type-error: expected a cons or NIL") : pair[index];
}

static LispValue reverse(LispWorld *world, LispValue list)
{
    uint32_t count;
    if (!lisp_list_length(world, list, &count)) {
        return lisp_error(world, "type-error: expected a proper list");
    }
    if (!lisp_reserve(world, count, 0)) {
        return LISP_NIL;
    }
    LispValue result = LISP_NIL, item;
    while (lisp_take(world, &list, &item)) {
        result = lisp_cons(world, item, result);
    }
    return result;
}

bool lisp_sequence_length(LispWorld *world, LispValue seq, uint32_t *count)
{
    const LispValue *record = lisp_object_record(world, seq);
    if (record != NULL) {
        uint32_t kind = record[0] & 255u;
        if (kind == LISP_STRING || kind == LISP_VECTOR || kind == LISP_BYTES) {
            *count = record[2];
            return true;
        }
        return false;
    }
    return lisp_list_length(world, seq, count);
}

static LispValue nth(LispWorld *world, LispValue index, LispValue list)
{
    uint32_t position = index >> 2, count;
    LispValue value = LISP_NIL;
    if ((index & 3u) == 0) {
        /* Bound the prefix even for a cyclic list and a very large index. */
        if (position < world->pairs_used && lisp_number(index) >= 0) {
            for (uint32_t i = 0; i <= position; i++) {
                if (list == LISP_NIL) {
                    return LISP_NIL;
                }
                const LispValue *pair = lisp_pair(world, list);
                if (pair == NULL) {
                    break;
                }
                value = pair[0];
                list = pair[1];
            }
        }
        if (lisp_list_length(world, list, &count)) {
            return lisp_number(index) < 0 ? lisp_error(world, "index-error: negative list index")
                                          : value;
        }
    }
    return lisp_error(world, "type-error: NTH requires a fixnum and proper list");
}

static LispValue concatenate(LispWorld *world, LispValue arguments, bool lists)
{
    if (arguments == LISP_NIL && !lists) {
        return lisp_error(world, "program-error: LIST* requires an argument");
    }
    if (arguments == LISP_NIL) {
        return LISP_NIL;
    }
    uint32_t total = 0;
    LispValue cursor = arguments, item;
    while (lisp_take(world, &cursor, &item) && cursor != LISP_NIL) {
        uint32_t count = 1;
        if (lists && !lisp_list_length(world, item, &count)) {
            return lisp_error(world, "type-error: APPEND requires proper nonfinal lists");
        }
        total += count;
    }
    if (!lisp_reserve(world, total, 0)) {
        return LISP_NIL;
    }
    LispValue result = LISP_NIL;
    LispValue *link = &result;
    while (lisp_take(world, &arguments, &item) && arguments != LISP_NIL) {
        if (lists) {
            LispValue element;
            while (lisp_take(world, &item, &element)) {
                lisp_store(world, link, lisp_cons(world, element, LISP_NIL));
                link = lisp_pair(world, *link) + 1;
            }
        } else {
            lisp_store(world, link, lisp_cons(world, item, LISP_NIL));
            link = lisp_pair(world, *link) + 1;
        }
    }
    lisp_store(world, link, item);
    return result;
}

static bool equal(LispWorld *world, LispValue a, LispValue b, uint32_t depth)
{
    if (a == b) {
        return true;
    }
    if (depth >= LISP_DEPTH) {
        lisp_error(world, "storage-condition: EQUAL traversal limit");
        return false;
    }
    uint32_t remaining = world->pairs_used;
    while (a != b) {
        const LispValue *left = lisp_pair(world, a);
        const LispValue *right = lisp_pair(world, b);
        if (left == NULL || right == NULL) {
            const LispValue *x = lisp_object(world, a, LISP_STRING);
            const LispValue *y = lisp_object(world, b, LISP_STRING);
            if (x != NULL && y != NULL) {
                return x[0] == y[0] && memcmp(x + 1, y + 1, x[0] * sizeof(*x)) == 0;
            }
            return lisp_eql(world, a, b);
        }
        if (remaining == 0) {
            lisp_error(world, "program-error: cyclic EQUAL comparison");
            return false;
        }
        remaining--;
        if (!equal(world, left[0], right[0], depth + 1u)) {
            return false;
        }
        a = left[1];
        b = right[1];
    }
    return true;
}

bool lisp_equal(LispWorld *world, LispValue left, LispValue right)
{
    return equal(world, left, right, 0);
}

static LispValue single(LispWorld *world, const char *name, LispValue value)
{
    if (strcmp(name, "CAR") == 0 || strcmp(name, "CDR") == 0) {
        return field(world, value, name[1] == 'A' ? 0 : 1);
    }
    if (strcmp(name, "LENGTH") == 0) {
        uint32_t count;
        return lisp_sequence_length(world, value, &count)
                   ? lisp_fixnum((int32_t)count)
                   : lisp_error(world, "type-error: expected a sequence");
    }
    if (strcmp(name, "REVERSE") == 0) {
        return reverse(world, value);
    }
    bool yes;
    if (strcmp(name, "ATOM") == 0) {
        yes = lisp_pair(world, value) == NULL;
    } else if (strcmp(name, "CONSP") == 0) {
        yes = lisp_pair(world, value) != NULL;
    } else if (strcmp(name, "SYMBOLP") == 0) {
        yes = value == LISP_NIL || value == LISP_TRUE ||
              lisp_object(world, value, LISP_SYMBOL) != NULL;
    } else if (strcmp(name, "NUMBERP") == 0) {
        yes = (value & 3u) == 0 || lisp_object(world, value, LISP_FIXED) != NULL;
    } else {
        yes = value == LISP_NIL;
    }
    return yes ? LISP_TRUE : LISP_NIL;
}

static LispValue dual(LispWorld *world, const char *name, LispValue first, LispValue second)
{
    if (strcmp(name, "CONS") == 0) {
        return lisp_cons(world, first, second);
    }
    if (strcmp(name, "NTH") == 0) {
        return nth(world, first, second);
    }
    if (strcmp(name, "EQUAL") == 0) {
        return lisp_equal(world, first, second) ? LISP_TRUE : LISP_NIL;
    }
    LispValue *pair = lisp_pair(world, first);
    if (pair == NULL) {
        return lisp_error(world, "type-error: expected a mutable cons");
    }
    lisp_store(world, &pair[name[5] == 'A' ? 0 : 1], second);
    return first;
}

LispValue lisp_list_op(LispWorld *world, const char *name, LispValue arguments)
{
    if (strcmp(name, "LIST") == 0) {
        return arguments;
    }
    if (strcmp(name, "LIST*") == 0 || strcmp(name, "APPEND") == 0) {
        return concatenate(world, arguments, name[0] == 'A');
    }
    bool takes_two = strcmp(name, "CONS") == 0 || strcmp(name, "NTH") == 0 ||
                     strcmp(name, "EQUAL") == 0 || (name[0] == 'R' && name[1] == 'P');
    LispValue first, second;
    if (!lisp_take(world, &arguments, &first) ||
        (takes_two && !lisp_take(world, &arguments, &second)) || arguments != LISP_NIL) {
        if (strcmp(name, "CAR") == 0 || strcmp(name, "CDR") == 0) {
            return lisp_error(world, "program-error: CAR and CDR take one argument");
        }
        return lisp_error(world, "program-error: incorrect list primitive arity");
    }
    return takes_two ? dual(world, name, first, second) : single(world, name, first);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
