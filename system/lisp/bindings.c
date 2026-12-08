/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

static LispValue *find_slot(LispWorld *world, LispValue name, LispValue environment)
{
    LispValue binding;
    while (lisp_take(world, &environment, &binding)) {
        LispValue *entry = lisp_pair(world, binding);
        if (entry != NULL && entry[0] == name) {
            return entry + 1;
        }
    }
    return NULL;
}

bool lisp_proclaimed_special(LispWorld *world, LispValue name)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    return symbol != NULL && (symbol[LISP_SYM_FLAGS] & LISP_SPECIAL) != 0;
}

bool lisp_special_unbound(LispWorld *world, LispValue name)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    return symbol != NULL && symbol[LISP_SYM_VALUE] == LISP_UNBOUND;
}

void lisp_proclaim_special(LispWorld *world, LispValue name, LispValue value, bool initialize)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (initialize) {
        lisp_store(world, &symbol[LISP_SYM_VALUE], value);
    }
    symbol[LISP_SYM_FLAGS] |= LISP_SPECIAL;
}

static LispValue *dynamic_slot(LispWorld *world, LispValue name, LispValue *symbol)
{
    LispValue *slot = find_slot(world, name, world->specials);
    return slot == NULL ? symbol + LISP_SYM_VALUE : slot;
}

LispValue lisp_lookup_dynamic(LispWorld *world, LispValue name)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const LispValue *slot = symbol == NULL ? NULL : dynamic_slot(world, name, symbol);
    if (slot == NULL || *slot == LISP_UNBOUND) {
        return lisp_error(world, "unbound-variable");
    }
    return *slot;
}

void lisp_assign_dynamic(LispWorld *world, LispValue name, LispValue value)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol != NULL) {
        lisp_store(world, dynamic_slot(world, name, symbol), value);
    }
}

bool lisp_bind_dynamic(LispWorld *world, LispValue name, LispValue value)
{
    if (!lisp_bindable(world, name)) {
        lisp_error(world, "program-error: expected a special variable");
        return false;
    }
    if (!lisp_reserve(world, 2, 0)) {
        return false;
    }
    LispValue binding = lisp_cons(world, name, value);
    lisp_store(world, &world->specials, lisp_cons(world, binding, world->specials));
    return true;
}

static LispValue *value_slot(LispWorld *world, LispValue name, LispValue environment)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL) {
        return NULL;
    }
    LispValue *slot = find_slot(world, name, environment);
    if ((symbol[LISP_SYM_FLAGS] & LISP_SPECIAL) != 0 ||
        (slot != NULL && lisp_object(world, *slot, LISP_CELL) != NULL)) {
        return dynamic_slot(world, name, symbol);
    }
    return slot != NULL ? slot : symbol + LISP_SYM_VALUE;
}

LispValue lisp_lookup(LispWorld *world, LispValue name, LispValue environment)
{
    const LispValue *slot = value_slot(world, name, environment);
    if (slot == NULL || *slot == LISP_UNBOUND) {
        return lisp_error(world, "unbound-variable");
    }
    return *slot;
}

void lisp_assign(LispWorld *world, LispValue name, LispValue environment, LispValue value)
{
    LispValue *slot = value_slot(world, name, environment);
    if (slot != NULL) {
        lisp_store(world, slot, value);
    }
}

static bool bind_lexical(LispWorld *world, LispValue name, LispValue value,
                         LispValue *environment)
{
    if (!lisp_reserve(world, 2, 0)) {
        return false;
    }
    LispValue binding = lisp_cons(world, name, value);
    lisp_store(world, environment, lisp_cons(world, binding, *environment));
    return true;
}

bool lisp_mark_special_reference(LispWorld *world, LispValue name, LispValue *environment)
{
    /* Cells are internal. A cell in an interpreted binding marks a dynamic reference. */
    LispValue marker = lisp_alloc(world, LISP_CELL, 1);
    LispValue *slot = lisp_object(world, marker, LISP_CELL);
    if (slot == NULL) {
        return false;
    }
    slot[0] = LISP_NIL;
    return bind_lexical(world, name, marker, environment);
}

bool lisp_bind(LispWorld *world, LispValue name, LispValue value, LispValue *environment)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] == LISP_KEYWORD_PACKAGE) {
        lisp_error(world, "program-error: expected a variable");
        return false;
    }
    if ((symbol[LISP_SYM_FLAGS] & LISP_SPECIAL) != 0) {
        return lisp_bind_dynamic(world, name, value);
    }
    return bind_lexical(world, name, value, environment);
}

bool lisp_unpack_binding(LispWorld *world, LispValue binding, LispValue *name, LispValue *init)
{
    *name = binding;
    *init = LISP_NIL;
    if (lisp_take(world, &binding, name) && binding != LISP_NIL) {
        if (!lisp_take(world, &binding, init) || binding != LISP_NIL) {
            return false;
        }
    }
    return lisp_bindable(world, *name);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
