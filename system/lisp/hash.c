/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "hash.h"

#include <string.h>

#define HASH_BUCKET_COUNT 64u

static bool parse_test(LispWorld *world, LispValue args, uint32_t *test)
{
    *test = LISP_HASH_EQL;
    if (args == LISP_NIL) {
        return true;
    }
    LispValue keyword, name;
    if (!lisp_take(world, &args, &keyword) || !lisp_take(world, &args, &name) || args != LISP_NIL ||
        keyword != lisp_keyword(world, "TEST", 4)) {
        return false;
    }
    const LispValue *builtin = lisp_object(world, name, LISP_BUILTIN);
    if (builtin != NULL) {
        name = builtin[0];
    }
    if (lisp_named(world, name, "EQ")) {
        *test = LISP_HASH_EQ;
    } else if (lisp_named(world, name, "EQUAL")) {
        *test = LISP_HASH_EQUAL;
    } else if (!lisp_named(world, name, "EQL")) {
        return false;
    }
    return true;
}

bool lisp_hash_initialize(LispWorld *world, LispValue *table, uint32_t test)
{
    LispValue value = lisp_alloc(world, LISP_VECTOR, HASH_BUCKET_COUNT + 1u);
    LispValue *buckets = lisp_object(world, value, LISP_VECTOR);
    if (buckets == NULL) {
        return false;
    }
    buckets[0] = HASH_BUCKET_COUNT;
    for (uint32_t i = 0; i < HASH_BUCKET_COUNT; i++) {
        buckets[i + 1u] = LISP_NIL;
    }
    table[LISP_HASH_TEST] = test;
    table[LISP_HASH_HEAD] = LISP_NIL;
    table[LISP_HASH_TAIL] = LISP_NIL;
    lisp_store(world, &table[LISP_HASH_BUCKETS], value);
    return true;
}

static LispValue make_hash(LispWorld *world, LispValue args)
{
    uint32_t test;
    if (!parse_test(world, args, &test)) {
        return lisp_error(world, "program-error: expected hash table :TEST EQ, EQL or EQUAL");
    }
    LispValue table = LISP_NIL;
    uint32_t mark = lisp_root_mark(world);
    if (!lisp_root_push(world, &table, 1)) {
        return LISP_NIL;
    }
    lisp_store(world, &table, lisp_alloc(world, LISP_HASH, LISP_HASH_FIELDS));
    LispValue *record = lisp_object(world, table, LISP_HASH);
    bool ok = record != NULL && lisp_hash_initialize(world, record, test);
    lisp_root_restore(world, mark);
    return ok ? table : LISP_NIL;
}

static bool match(LispWorld *world, uint32_t test, LispValue left, LispValue right)
{
    if (test == LISP_HASH_EQL) {
        return lisp_eql(world, left, right);
    }
    if (test == LISP_HASH_EQUAL) {
        return lisp_equal(world, left, right);
    }
    return left == right;
}

static LispValue *find(LispWorld *world, uint32_t test, LispValue *link, LispValue key)
{
    while (*link != LISP_NIL) {
        LispValue *node = lisp_pair(world, *link);
        LispValue *entry = lisp_pair(world, node[0]);
        if (match(world, test, entry[0], key) || world->error != NULL) {
            return link;
        }
        link = &node[1];
    }
    return link;
}

static LispValue insert(LispWorld *world, LispValue *table, LispValue *bucket,
                        LispValue key, LispValue item)
{
    if (!lisp_reserve(world, 3, 0)) {
        return LISP_NIL;
    }
    LispValue entry = lisp_cons(world, key, item);
    LispValue node = lisp_cons(world, entry, LISP_NIL);
    LispValue indexed = lisp_cons(world, entry, *bucket);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    if (table[LISP_HASH_TAIL] == LISP_NIL) {
        lisp_store(world, &table[LISP_HASH_HEAD], node);
    } else {
        LispValue *tail = lisp_pair(world, table[LISP_HASH_TAIL]);
        lisp_store(world, &tail[1], node);
    }
    lisp_store(world, &table[LISP_HASH_TAIL], node);
    lisp_store(world, bucket, indexed);
    table[LISP_HASH_COUNT]++;
    return item;
}

bool lisp_hash_restore_entry(LispWorld *world, LispValue *table, LispValue key, LispValue item)
{
    uint32_t hash;
    uint32_t test = table[LISP_HASH_TEST];
    LispValue *buckets = lisp_object(world, table[LISP_HASH_BUCKETS], LISP_VECTOR);
    if (!lisp_hash_key(world, test, key, &hash)) {
        return false;
    }
    LispValue *bucket = &buckets[1u + (hash & (HASH_BUCKET_COUNT - 1u))];
    if (*find(world, test, bucket, key) != LISP_NIL || world->error != NULL) {
        return false;
    }
    insert(world, table, bucket, key, item);
    return world->error == NULL;
}

static void remove_entry(LispWorld *world, LispValue *table, LispValue *bucket)
{
    LispValue *indexed = lisp_pair(world, *bucket);
    LispValue entry = indexed[0];
    LispValue *link = &table[LISP_HASH_HEAD], previous = LISP_NIL;
    while (*link != LISP_NIL) {
        LispValue *node = lisp_pair(world, *link);
        if (node[0] == entry) {
            if (table[LISP_HASH_TAIL] == *link) {
                lisp_store(world, &table[LISP_HASH_TAIL], previous);
            }
            lisp_store(world, link, node[1]);
            lisp_store(world, bucket, indexed[1]);
            table[LISP_HASH_COUNT]--;
            return;
        }
        previous = *link;
        link = &node[1];
    }
}

static LispValue entries(LispWorld *world, const char *name, LispValue key, LispValue item,
                         LispValue *table)
{
    uint32_t hash;
    uint32_t test = table[LISP_HASH_TEST];
    LispValue *buckets = lisp_object(world, table[LISP_HASH_BUCKETS], LISP_VECTOR);
    if (!lisp_hash_key(world, test, key, &hash)) {
        return LISP_NIL;
    }
    LispValue *bucket = &buckets[1u + (hash & (HASH_BUCKET_COUNT - 1u))];
    LispValue *link = find(world, test, bucket, key);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    bool found = *link != LISP_NIL;
    if (name[0] == 'R') {
        if (found) {
            remove_entry(world, table, link);
        }
        return found ? LISP_TRUE : LISP_NIL;
    }
    if (!found) {
        return name[0] == '%' ? insert(world, table, bucket, key, item)
                             : lisp_two_values(world, item, LISP_NIL);
    }
    LispValue *entry = lisp_pair(world, lisp_pair(world, *link)[0]);
    if (name[0] == '%') {
        lisp_store(world, &entry[1], item);
        return item;
    }
    return lisp_two_values(world, entry[1], LISP_TRUE);
}

static LispValue table_op(LispWorld *world, const char *name, LispValue args)
{
    LispValue object;
    if (!lisp_take(world, &args, &object) || args != LISP_NIL) {
        return lisp_error(world, "program-error: expected one hash table");
    }
    LispValue *table = lisp_object(world, object, LISP_HASH);
    if (table == NULL) {
        return lisp_error(world, "type-error: expected a hash table");
    }
    if (name[0] == 'H') {
        return lisp_fixnum((int32_t)table[LISP_HASH_COUNT]);
    }
    LispValue *buckets = lisp_object(world, table[LISP_HASH_BUCKETS], LISP_VECTOR);
    for (uint32_t i = 0; i < HASH_BUCKET_COUNT; i++) {
        buckets[i + 1u] = LISP_NIL;
    }
    table[LISP_HASH_HEAD] = LISP_NIL;
    table[LISP_HASH_TAIL] = LISP_NIL;
    table[LISP_HASH_COUNT] = 0;
    return object;
}

LispValue lisp_hash_op(LispWorld *world, const char *name, LispValue args)
{
    if (name[0] == 'M') {
        return make_hash(world, args);
    }
    if (name[0] == 'C' || name[0] == 'H') {
        return table_op(world, name, args);
    }
    LispValue key, object, item = LISP_NIL;
    if (!lisp_take(world, &args, &key) || !lisp_take(world, &args, &object) ||
        ((name[0] == '%' || (name[0] == 'G' && args != LISP_NIL)) &&
         !lisp_take(world, &args, &item)) || args != LISP_NIL) {
        return lisp_error(world, "program-error: wrong number of hash arguments");
    }
    LispValue *table = lisp_object(world, object, LISP_HASH);
    if (table == NULL) {
        return lisp_error(world, "type-error: expected a hash table");
    }
    return entries(world, name, key, item, table);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
