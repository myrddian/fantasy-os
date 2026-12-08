/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "hash.h"

static uint32_t mix(uint32_t hash, uint32_t word)
{
    return (hash ^ word) * 16777619u;
}

static uint32_t equivalent_word(LispWorld *world, LispValue value)
{
    const LispValue *fixed = lisp_object(world, value, LISP_FIXED);
    return fixed == NULL ? value : mix(0x16f168u, fixed[0]);
}

bool lisp_eql(LispWorld *world, LispValue left, LispValue right)
{
    if (left == right) {
        return true;
    }
    const LispValue *a = lisp_object(world, left, LISP_FIXED);
    const LispValue *b = lisp_object(world, right, LISP_FIXED);
    return a != NULL && b != NULL && a[0] == b[0];
}

static bool structural(LispWorld *, LispValue, uint32_t *, uint32_t);

static bool hash_cons(LispWorld *world, LispValue input, uint32_t *hash, uint32_t depth)
{
    LispValue fast = input;
    const LispValue *pair;
    do {
        pair = lisp_pair(world, input);
        *hash = mix(*hash, 1u);
        if (!structural(world, pair[0], hash, depth + 1u)) {
            return false;
        }
        input = pair[1];
        LispValue ignored;
        if (lisp_take(world, &fast, &ignored)) {
            lisp_take(world, &fast, &ignored);
        }
        pair = lisp_pair(world, input);
        if (pair != NULL && fast == input) {
            lisp_error(world, "program-error: cyclic EQUAL hash key");
            return false;
        }
    } while (pair != NULL);
    return structural(world, input, hash, depth + 1u);
}

static bool structural(LispWorld *world, LispValue value, uint32_t *hash, uint32_t depth)
{
    if (depth >= LISP_DEPTH) {
        lisp_error(world, "program-error: cyclic or overnested EQUAL hash key");
        return false;
    }
    if (lisp_pair(world, value) != NULL) {
        return hash_cons(world, value, hash, depth);
    }
    const LispValue *string = lisp_object(world, value, LISP_STRING);
    if (string != NULL) {
        *hash = mix(mix(*hash, 2u), string[0]);
        for (uint32_t i = 0; i < string[0]; i++) {
            *hash = mix(*hash, string[i + 1u]);
        }
    } else {
        *hash = mix(mix(*hash, 0u), equivalent_word(world, value));
    }
    return true;
}

bool lisp_hash_key(LispWorld *world, uint32_t test, LispValue key, uint32_t *hash)
{
    *hash = 2166136261u;
    if (test == LISP_HASH_EQUAL) {
        return structural(world, key, hash, 0);
    }
    *hash = mix(*hash, test == LISP_HASH_EQL ? equivalent_word(world, key) : key);
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
