/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "heap.h"

#include <string.h>

static bool count_scalars(const char *bytes, uint32_t length, uint32_t *count)
{
    *count = 0;
    while (length != 0) {
        uint32_t scalar;
        uint32_t width = lisp_utf8_decode(bytes, length, &scalar);
        if (width == 0) {
            return false;
        }
        bytes += width;
        length -= width;
        (*count)++;
    }
    return true;
}

LispValue lisp_string(LispWorld *world, const char *bytes, uint32_t length)
{
    uint32_t count;
    if (!count_scalars(bytes, length, &count)) {
        return lisp_error(world, "reader-error: invalid UTF-8");
    }
    LispValue value = lisp_alloc(world, LISP_STRING, count + 1u);
    LispValue *string = lisp_object(world, value, LISP_STRING);
    if (string == NULL) {
        return LISP_NIL;
    }
    string[0] = count;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t width = lisp_utf8_decode(bytes, length, &string[i + 1u]);
        bytes += width;
        length -= width;
    }
    return value;
}

static const LispValue *name_string(LispWorld *world, LispValue value)
{
    LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    return symbol == NULL ? NULL : lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
}

static bool name_matches(LispWorld *world, LispValue value, const char *name, uint32_t length)
{
    const LispValue *string = name_string(world, value);
    if (string == NULL || string[0] > length) {
        return false;
    }
    for (uint32_t i = 0; i < string[0]; i++) {
        uint32_t scalar;
        uint32_t width = lisp_utf8_decode(name, length, &scalar);
        if (width == 0 || string[i + 1u] != scalar) {
            return false;
        }
        name += width;
        length -= width;
    }
    return length == 0;
}

bool lisp_named(LispWorld *world, LispValue value, const char *name)
{
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return false;
    }
    const LispValue *string = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    uint32_t length = (uint32_t)strlen(name);
    if (string == NULL || string[0] != length) {
        return false;
    }
    for (uint32_t i = 0; i < length; i++) {
        if (string[i + 1u] != (uint8_t)name[i]) {
            return false;
        }
    }
    return true;
}

bool lisp_same_name(LispWorld *world, LispValue left, LispValue right)
{
    const LispValue *a = name_string(world, left);
    const LispValue *b = name_string(world, right);
    return a != NULL && b != NULL && a[0] == b[0] &&
           memcmp(a + 1, b + 1, a[0] * sizeof(*a)) == 0;
}

bool lisp_bindable(LispWorld *world, LispValue name)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    return symbol != NULL && symbol[LISP_SYM_PACKAGE] != LISP_KEYWORD_PACKAGE;
}

static LispValue make_symbol(LispWorld *world, LispValue string, uint32_t package)
{
    LispValue value = lisp_alloc(world, LISP_SYMBOL, LISP_SYM_FIELDS);
    LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    if (symbol == NULL) {
        return LISP_NIL;
    }
    lisp_store(world, &symbol[LISP_SYM_NAME], string);
    symbol[LISP_SYM_PACKAGE] = package;
    lisp_store(world, &symbol[LISP_SYM_VALUE], package == LISP_KEYWORD_PACKAGE ? value : LISP_UNBOUND);
    symbol[LISP_SYM_FUNCTION] = LISP_UNBOUND;
    symbol[LISP_SYM_MACRO] = LISP_UNBOUND;
    symbol[LISP_SYM_PROPERTIES] = LISP_NIL;
    return value;
}

static LispValue intern(LispWorld *world, const char *name, uint32_t length, uint32_t package)
{
    uint32_t hash = package;
    for (uint32_t i = 0; i < length; i++) {
        hash = 33u * hash + (uint8_t)name[i];
    }
    LispValue *bucket = &world->interned[hash % LISP_INTERN_BUCKETS];
    LispValue cursor = *bucket, entry;
    while (lisp_take(world, &cursor, &entry)) {
        LispValue *symbol = lisp_object(world, entry, LISP_SYMBOL);
        if (symbol[LISP_SYM_PACKAGE] == package && name_matches(world, entry, name, length)) {
            return entry;
        }
    }

    /* The name, symbol and bucket link publish together. */
    if (length > LISP_OBJECT_PAGES * 1024u - 4u ||
        !lisp_reserve(world, 1, 16u + (2u << lisp_header_order(lisp_object_words(length + 1u))))) {
        return lisp_error(world, "storage-condition: symbol name is too large");
    }
    LispValue string = lisp_string(world, name, length);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    LispValue value = make_symbol(world, string, package);
    if (world->error == NULL) {
        lisp_store(world, bucket, lisp_cons(world, value, *bucket));
    }
    return value;
}

/* The band reader has already checked namespace membership and name uniqueness. */
bool lisp_restore_symbol(LispWorld *world, LispValue value)
{
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    const LispValue *name = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    uint32_t hash = symbol[LISP_SYM_PACKAGE];
    for (uint32_t i = 0; i < name[0]; i++) {
        char bytes[4];
        uint32_t count = lisp_utf8_encode(name[1u + i], bytes);
        for (uint32_t j = 0; j < count; j++) {
            hash = 33u * hash + (uint8_t)bytes[j];
        }
    }
    LispValue *bucket = &world->interned[hash % LISP_INTERN_BUCKETS];
    LispValue link = lisp_cons(world, value, *bucket);
    if (world->error != NULL) {
        return false;
    }
    lisp_store(world, bucket, link);
    return true;
}

LispValue lisp_intern(LispWorld *world, const char *name, uint32_t length)
{
    if (length == 3 && memcmp(name, "NIL", 3) == 0) {
        return LISP_NIL;
    }
    if (length == 1 && name[0] == 'T') {
        return LISP_TRUE;
    }
    return intern(world, name, length, LISP_USER_PACKAGE);
}

LispValue lisp_keyword(LispWorld *world, const char *name, uint32_t length)
{
    return intern(world, name, length, LISP_KEYWORD_PACKAGE);
}

LispValue lisp_gensym(LispWorld *world, LispValue prefix)
{
    char name[LISP_LINE];
    uint32_t size = 1;
    name[0] = 'G';
    if (prefix != LISP_NIL) {
        const LispValue *text = lisp_object(world, prefix, LISP_STRING);
        if (text == NULL || !lisp_utf8_string(text, name, LISP_LINE - 10u, &size)) {
            return lisp_error(world, "type-error: expected a short GENSYM prefix");
        }
    }
    char digits[10];
    uint32_t count = 0, number = world->gensym;
    do {
        digits[count++] = (char)('0' + number % 10u);
        number /= 10u;
    } while (number != 0);
    while (count != 0) {
        name[size++] = digits[--count];
    }
    if (!lisp_reserve(world, 0, 16u + (2u << lisp_header_order(lisp_object_words(size + 1u))))) {
        return LISP_NIL;
    }
    world->gensym++;
    return make_symbol(world, lisp_string(world, name, size), 0);
}

LispValue lisp_join_name(LispWorld *world, const char *ignored, LispValue args)
{
    (void)ignored;
    char bytes[LISP_LINE];
    uint32_t size = 0;
    LispValue value;
    while (lisp_take(world, &args, &value)) {
        const LispValue *text = lisp_object(world, value, LISP_STRING);
        if (text == NULL) {
            text = name_string(world, value);
        }
        uint32_t part;
        if (text == NULL || !lisp_utf8_string(text, bytes + size, sizeof(bytes) - size, &part)) {
            return lisp_error(world, "type-error: expected short symbol name parts");
        }
        size += part;
    }
    return lisp_intern(world, bytes, size);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
