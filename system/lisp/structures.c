/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "structures.h"

#include <string.h>

LispValue lisp_struct_descriptor(LispWorld *world, LispValue name)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL) {
        return LISP_NIL;
    }
    LispValue value = symbol[LISP_SYM_PROPERTIES];
    return lisp_object(world, value, LISP_STRUCT_DESCRIPTOR) == NULL ? LISP_NIL : value;
}

static bool valid_layout(LispWorld *world, LispValue slots, LispValue defaults)
{
    uint32_t count, default_count;
    if (!lisp_list_length(world, slots, &count) ||
        !lisp_list_length(world, defaults, &default_count) || count != default_count) {
        return false;
    }
    LispValue slot;
    while (lisp_take(world, &slots, &slot)) {
        if (!lisp_bindable(world, slot)) {
            return false;
        }
        LispValue rest = slots, later;
        while (lisp_take(world, &rest, &later)) {
            if (slot == later) {
                return false;
            }
        }
    }
    return true;
}

static bool same_layout(LispWorld *world, const LispValue *vector, LispValue list)
{
    uint32_t index = 0;
    LispValue slot;
    while (lisp_take(world, &list, &slot)) {
        if (index == vector[0] || slot != vector[++index]) {
            return false;
        }
    }
    return index == vector[0];
}

static LispValue define_struct(LispWorld *world, LispValue args)
{
    LispValue name, slots, defaults;
    if (!lisp_take(world, &args, &name) || !lisp_bindable(world, name) ||
        !lisp_take(world, &args, &slots) || !lisp_take(world, &args, &defaults) ||
        args != LISP_NIL || !valid_layout(world, slots, defaults)) {
        return lisp_error(world, "program-error: malformed struct layout");
    }
    LispValue existing = lisp_struct_descriptor(world, name);
    LispValue *type = lisp_object(world, existing, LISP_STRUCT_DESCRIPTOR);
    if (type != NULL) {
        const LispValue *old = lisp_object(world, type[LISP_TYPE_SLOTS], LISP_VECTOR);
        if (!same_layout(world, old, slots)) {
            return lisp_error(world, "program-error: incompatible struct layout");
        }
        LispValue values = lisp_vector(world, defaults);
        if (world->error == NULL) {
            lisp_store(world, &type[LISP_TYPE_DEFAULTS], values);
        }
        return name;
    }
    LispValue roots[3] = {LISP_NIL, LISP_NIL, LISP_NIL};
    uint32_t mark = lisp_root_mark(world);
    if (!lisp_root_push(world, roots, 3)) {
        return LISP_NIL;
    }
    lisp_store(world, &roots[0], lisp_vector(world, slots));
    if (world->error == NULL) {
        lisp_store(world, &roots[1], lisp_vector(world, defaults));
    }
    if (world->error == NULL) {
        lisp_store(world, &roots[2], lisp_alloc(world, LISP_STRUCT_DESCRIPTOR, LISP_TYPE_FIELDS));
        type = lisp_object(world, roots[2], LISP_STRUCT_DESCRIPTOR);
        if (type != NULL) {
            lisp_store(world, &type[LISP_TYPE_NAME], name);
            lisp_store(world, &type[LISP_TYPE_SLOTS], roots[0]);
            lisp_store(world, &type[LISP_TYPE_DEFAULTS], roots[1]);
            LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
            lisp_store(world, &symbol[LISP_SYM_PROPERTIES], roots[2]);
        }
    }
    lisp_root_restore(world, mark);
    return name;
}

static LispValue make_struct(LispWorld *world, LispValue descriptor, LispValue args)
{
    const LispValue *type = lisp_object(world, descriptor, LISP_STRUCT_DESCRIPTOR);
    const LispValue *slots = lisp_object(world, type[LISP_TYPE_SLOTS], LISP_VECTOR);
    uint32_t count;
    if (!lisp_list_length(world, args, &count) || count != slots[0]) {
        return lisp_error(world, "program-error: wrong number of struct fields");
    }
    LispValue value = lisp_alloc(world, LISP_STRUCT, count + LISP_STRUCT_FIRST);
    LispValue *instance = lisp_object(world, value, LISP_STRUCT);
    if (instance != NULL) {
        lisp_store(world, &instance[LISP_STRUCT_TAG], descriptor);
        instance[LISP_STRUCT_COUNT] = count;
        LispValue item;
        for (uint32_t i = 0; i < count; i++) {
            lisp_take(world, &args, &item);
            lisp_store(world, &instance[LISP_STRUCT_FIRST + i], item);
        }
    }
    return value;
}

static LispValue copy_struct(LispWorld *world, const LispValue *old)
{
    uint32_t count = old[LISP_STRUCT_COUNT] + LISP_STRUCT_FIRST;
    LispValue copy = lisp_alloc(world, LISP_STRUCT, count);
    LispValue *instance = lisp_object(world, copy, LISP_STRUCT);
    if (instance != NULL) {
        lisp_store(world, &instance[LISP_STRUCT_TAG], old[LISP_STRUCT_TAG]);
        instance[LISP_STRUCT_COUNT] = old[LISP_STRUCT_COUNT];
        for (uint32_t i = LISP_STRUCT_FIRST; i < count; i++) {
            lisp_store(world, &instance[i], old[i]);
        }
    }
    return copy;
}

static bool index_of(LispValue index, uint32_t count, uint32_t *out)
{
    if ((index & 3u) != 0 || lisp_number(index) < 0 ||
        (uint32_t)lisp_number(index) >= count) {
        return false;
    }
    *out = (uint32_t)lisp_number(index);
    return true;
}

static LispValue register_accessor(LispWorld *world, LispValue descriptor, LispValue args)
{
    LispValue name, index;
    uint32_t offset;
    const LispValue *type = lisp_object(world, descriptor, LISP_STRUCT_DESCRIPTOR);
    const LispValue *slots = lisp_object(world, type[LISP_TYPE_SLOTS], LISP_VECTOR);
    if (!lisp_take(world, &args, &name) || !lisp_bindable(world, name) ||
        !lisp_take(world, &args, &index) || args != LISP_NIL ||
        !index_of(index, slots[0], &offset)) {
        return lisp_error(world, "program-error: malformed struct accessor metadata");
    }
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    LispValue value = lisp_cons(world, descriptor, index);
    if (world->error == NULL) {
        lisp_store(world, &symbol[LISP_SYM_PROPERTIES], value);
    }
    return name;
}

static LispValue read_or_copy(LispWorld *world, const char *name, LispValue descriptor, LispValue args)
{
    LispValue object;
    if (!lisp_take(world, &args, &object)) {
        return lisp_error(world, "program-error: expected a struct argument");
    }
    LispValue *instance = lisp_object(world, object, LISP_STRUCT);
    bool exact = instance != NULL && instance[LISP_STRUCT_TAG] == descriptor;
    if (strcmp(name, "%STRUCT-IS") == 0 && args == LISP_NIL) {
        return exact ? LISP_TRUE : LISP_NIL;
    }
    if (!exact) {
        return lisp_error(world, "type-error: expected exact struct type");
    }
    if (strcmp(name, "%STRUCT-COPY") == 0 && args == LISP_NIL) {
        return copy_struct(world, instance);
    }
    LispValue index;
    uint32_t offset;
    if (strcmp(name, "%STRUCT-SLOT") == 0 && lisp_take(world, &args, &index) &&
        index_of(index, instance[LISP_STRUCT_COUNT], &offset) && args == LISP_NIL) {
        return instance[LISP_STRUCT_FIRST + offset];
    }
    return lisp_error(world, "program-error: invalid struct operation arguments");
}

static LispValue write_accessor(LispWorld *world, LispValue args)
{
    LispValue name, object, value;
    if (!lisp_take(world, &args, &name) || !lisp_take(world, &args, &object) ||
        !lisp_take(world, &args, &value) || args != LISP_NIL) {
        return lisp_error(world, "program-error: struct place takes one operand");
    }
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const LispValue *binding = symbol == NULL ? NULL : lisp_pair(world, symbol[LISP_SYM_PROPERTIES]);
    LispValue *instance = lisp_object(world, object, LISP_STRUCT);
    uint32_t offset;
    if (binding == NULL || instance == NULL || instance[LISP_STRUCT_TAG] != binding[0] ||
        !index_of(binding[1], instance[LISP_STRUCT_COUNT], &offset)) {
        return lisp_error(world, "type-error: expected registered accessor and exact struct type");
    }
    lisp_store(world, &instance[LISP_STRUCT_FIRST + offset], value);
    return value;
}

LispValue lisp_struct_op(LispWorld *world, const char *name, LispValue args)
{
    if (strcmp(name, "%DEFINE-STRUCT") == 0) {
        return define_struct(world, args);
    }
    if (strcmp(name, "%STRUCT-ACCESSOR-SET") == 0) {
        return write_accessor(world, args);
    }
    LispValue type;
    if (!lisp_take(world, &args, &type)) {
        return lisp_error(world, "program-error: missing struct type");
    }
    LispValue descriptor = lisp_struct_descriptor(world, type);
    if (descriptor == LISP_NIL) {
        return lisp_error(world, "type-error: unknown struct type");
    }
    if (strcmp(name, "%STRUCT-MAKE") == 0) {
        return make_struct(world, descriptor, args);
    }
    if (strcmp(name, "%STRUCT-ACCESSOR") == 0) {
        return register_accessor(world, descriptor, args);
    }
    return read_or_copy(world, name, descriptor, args);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
