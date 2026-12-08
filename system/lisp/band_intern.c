/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"

#include <stdlib.h>
#include <string.h>

bool lisp_restore_symbol(LispWorld *, LispValue);

static const LispValue *name_words(LispWorld *world, LispValue value)
{
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    return lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
}

static int32_t compare(LispWorld *world, LispValue left, LispValue right)
{
    const LispValue *a = name_words(world, left);
    const LispValue *b = name_words(world, right);
    uint32_t count = a[0] < b[0] ? a[0] : b[0];
    for (uint32_t i = 1; i <= count; i++) {
        if (a[i] != b[i]) {
            return a[i] < b[i] ? -1 : 1;
        }
    }
    return a[0] < b[0] ? -1 : a[0] != b[0];
}

static void merge(LispWorld *world, LispValue *to, const LispValue *from,
                  uint32_t start, uint32_t width, uint32_t count)
{
    uint32_t left = start;
    uint32_t middle = width < count - left ? left + width : count;
    uint32_t right = middle;
    uint32_t end = width < count - right ? right + width : count;
    while (start < end) {
        LISP_POLL_EVERY(start, 31u);
        if (right == end ||
            (left != middle && compare(world, from[left], from[right]) <= 0)) {
            to[start++] = from[left++];
        } else {
            to[start++] = from[right++];
        }
    }
}

static bool sort_names(LispWorld *world, LispValue *values, uint32_t count)
{
    if (count < 2) {
        return true;
    }
    LispValue *temp = malloc(count * sizeof(*temp));
    if (temp == NULL) {
        return false;
    }
    for (uint32_t width = 1; width < count; width *= 2u) {
        for (uint32_t i = 0; i < count; i += 2u * width) {
            merge(world, temp, values, i, width, count);
        }
        memcpy(values, temp, count * sizeof(*temp));
    }
    free(temp);
    return true;
}

static bool package_vector(LispWorld *world, uint32_t package, LispValue *root)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < LISP_INTERN_BUCKETS; i++) {
        LispValue bucket = world->interned[i], value;
        while (lisp_take(world, &bucket, &value)) {
            const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
            if (symbol[LISP_SYM_PACKAGE] == package) {
                count++;
            }
        }
    }
    lisp_store(world, root, lisp_alloc(world, LISP_VECTOR, count + 1u));
    LispValue *vector = lisp_object(world, *root, LISP_VECTOR);
    if (vector == NULL) {
        return false;
    }
    vector[0] = count;
    uint32_t at = 1;
    for (uint32_t i = 0; i < LISP_INTERN_BUCKETS; i++) {
        LispValue bucket = world->interned[i], value;
        while (lisp_take(world, &bucket, &value)) {
            const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
            if (symbol[LISP_SYM_PACKAGE] == package) {
                lisp_store(world, &vector[at++], value);
            }
        }
    }
    return sort_names(world, vector + 1, count);
}

bool band_intern_vectors(LispWorld *world, LispValue *roots)
{
    return package_vector(world, LISP_USER_PACKAGE, &roots[BAND_USERS]) &&
           package_vector(world, LISP_KEYWORD_PACKAGE, &roots[BAND_KEYWORDS]);
}

static bool adopted_package(BandLoad *load, LispValue value, uint32_t package, uint32_t *count)
{
    LispWorld *world = load->world;
    const LispValue *vector = lisp_object(world, value, LISP_VECTOR);
    if (vector == NULL) {
        return false;
    }
    for (uint32_t i = 1; i <= vector[0]; i++) {
        LispValue entry = vector[i];
        const LispValue *symbol = lisp_object(world, entry, LISP_SYMBOL);
        if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != package ||
            (i > 1 && compare(world, vector[i - 1u], entry) >= 0) ||
            (package == LISP_USER_PACKAGE &&
             (lisp_named(world, entry, "NIL") || lisp_named(world, entry, "T"))) ||
            !lisp_restore_symbol(world, entry)) {
            return false;
        }
    }
    *count = vector[0];
    return true;
}

bool band_restore_interns(BandLoad *load, const LispValue *roots)
{
    uint32_t counts[3] = {0, 0, 0};
    for (uint32_t i = 0; i < load->object_count; i++) {
        if (load->records[i].kind == LISP_SYMBOL) {
            const LispValue *symbol = lisp_object(load->world, load->values[i], LISP_SYMBOL);
            counts[symbol[LISP_SYM_PACKAGE]]++;
        }
    }
    uint32_t users, keywords;
    return adopted_package(load, roots[BAND_USERS], LISP_USER_PACKAGE, &users) &&
           adopted_package(load, roots[BAND_KEYWORDS], LISP_KEYWORD_PACKAGE, &keywords) &&
           users == counts[LISP_USER_PACKAGE] && keywords == counts[LISP_KEYWORD_PACKAGE];
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
