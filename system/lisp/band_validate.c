/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "band.h"
#include "hash.h"
#include "structures.h"

static bool has_kind(LispWorld *world, LispValue value, uint32_t kind)
{
    return lisp_object(world, value, kind) != NULL;
}

static bool symbol_type(LispWorld *world, LispValue value)
{
    return value == LISP_NIL || value == LISP_TRUE || has_kind(world, value, LISP_SYMBOL);
}

static bool function_type(LispWorld *world, LispValue value)
{
    return value == LISP_UNBOUND || has_kind(world, value, LISP_CLOSURE) ||
           has_kind(world, value, LISP_BUILTIN);
}

static bool basic_symbol(LispWorld *world, LispValue identity, const LispValue *symbol)
{
    if (!has_kind(world, symbol[LISP_SYM_NAME], LISP_STRING) ||
        !function_type(world, symbol[LISP_SYM_FUNCTION]) ||
        !function_type(world, symbol[LISP_SYM_MACRO])) {
        return false;
    }
    if (symbol[LISP_SYM_PACKAGE] == LISP_KEYWORD_PACKAGE) {
        return symbol[LISP_SYM_VALUE] == identity && symbol[LISP_SYM_FLAGS] == 0 &&
               symbol[LISP_SYM_FUNCTION] == LISP_UNBOUND && symbol[LISP_SYM_MACRO] == LISP_UNBOUND;
    }
    return true;
}

static bool structure_type(LispWorld *world, const LispValue *descriptor)
{
    const LispValue *slots = lisp_object(world, descriptor[LISP_TYPE_SLOTS], LISP_VECTOR);
    const LispValue *defaults = lisp_object(world, descriptor[LISP_TYPE_DEFAULTS], LISP_VECTOR);
    if (!has_kind(world, descriptor[LISP_TYPE_NAME], LISP_SYMBOL) ||
        slots == NULL || defaults == NULL || slots[0] != defaults[0]) {
        return false;
    }
    for (uint32_t i = 1; i <= slots[0]; i++) {
        if (!has_kind(world, slots[i], LISP_SYMBOL)) {
            return false;
        }
    }
    return true;
}

static bool structure_value(LispWorld *world, const LispValue *instance)
{
    const LispValue *kind = lisp_object(world, instance[LISP_STRUCT_TAG], LISP_STRUCT_DESCRIPTOR);
    if (kind == NULL) {
        return false;
    }
    const LispValue *slots = lisp_object(world, kind[LISP_TYPE_SLOTS], LISP_VECTOR);
    return slots != NULL && slots[0] == instance[LISP_STRUCT_COUNT];
}

static bool lexical_environment(LispWorld *world, LispValue environment)
{
    uint32_t count;
    if (!lisp_list_length(world, environment, &count)) {
        return false;
    }
    LispValue binding;
    while (lisp_take(world, &environment, &binding)) {
        const LispValue *pair = lisp_pair(world, binding);
        if (pair == NULL || !lisp_bindable(world, pair[0])) {
            return false;
        }
    }
    return true;
}

static bool closure_type(LispWorld *world, const LispValue *closure)
{
    if (has_kind(world, closure[0], LISP_METHOD_BODY)) {
        return closure[1] == 0;
    }
    const LispValue *code = lisp_object(world, closure[0], LISP_NATIVE_CODE);
    if (code == NULL) {
        return false;
    }
    uint32_t captures = code[LISP_CODE_CAPTURES];
    if (captures > closure[1] || closure[1] - captures > 1u) {
        return false;
    }
    for (uint32_t i = 0; i < captures; i++) {
        if (!has_kind(world, closure[2u + i], LISP_CELL)) {
            return false;
        }
    }
    return closure[1] == captures || lexical_environment(world, closure[2u + captures]);
}

static bool valid_methods(LispWorld *world, LispValue list)
{
    uint32_t count;
    if (!lisp_list_length(world, list, &count) || count == 0) {
        return false;
    }
    LispValue entry;
    while (lisp_take(world, &list, &entry)) {
        const LispValue *method = lisp_pair(world, entry);
        if (method == NULL ||
            (method[0] != LISP_NIL && !has_kind(world, method[0], LISP_STRUCT_DESCRIPTOR)) ||
            !has_kind(world, method[1], LISP_CLOSURE)) {
            return false;
        }
    }
    return true;
}

static bool valid_params(LispWorld *world, const LispValue *code)
{
    uint32_t argument_slots;
    LispValue params = code[LISP_CODE_PARAMS];
    return params == LISP_UNBOUND ||
           (lisp_parameters_valid(world, params) &&
            lisp_parameter_slots(world, params, &argument_slots) &&
            argument_slots == code[LISP_CODE_ARGS]);
}

static bool valid_templates(LispWorld *world, LispValue value, uint32_t id)
{
    const LispValue *templates = lisp_object(world, value, LISP_VECTOR);
    if (templates == NULL) {
        return value == LISP_NIL;
    }
    for (uint32_t i = 1; i <= templates[0]; i++) {
        const LispValue *code = lisp_object(world, templates[i], LISP_NATIVE_CODE);
        if (code == NULL || code[LISP_CODE_MODULE] != id) {
            return false;
        }
    }
    return true;
}

static bool validate_code(BandLoad *load, const LispValue *code)
{
    LispWorld *world = load->world;
    uint32_t id = code[LISP_CODE_MODULE];
    if (id == 0 || id > load->module_count) {
        return false;
    }
    BandModule *module = &load->modules[id - 1u];
    LispValue constants = code[LISP_CODE_CONSTANTS], templates = code[LISP_CODE_TEMPLATES];
    const LispValue *vector = lisp_object(world, constants, LISP_VECTOR);
    uint32_t first = code[LISP_CODE_FIRST], count = code[LISP_CODE_COUNT];
    uint32_t slots = code[LISP_CODE_SLOTS], captures = code[LISP_CODE_CAPTURES];
    if (vector == NULL || vector[0] != module->view.literal_count ||
        first >= module->view.entry_count || count == 0 || count > module->view.entry_count - first ||
        slots > LISP_NATIVE_LIMIT || captures >= slots || code[LISP_CODE_ARGS] >= slots - captures ||
        !valid_params(world, code)) {
        return false;
    }
    if (module->constants != LISP_NIL) {
        return module->constants == constants && module->templates == templates;
    }
    if (!valid_templates(world, templates, id)) {
        return false;
    }
    module->constants = constants;
    module->templates = templates;
    return true;
}

static bool restore_hash(BandLoad *load, ModuleReader in, LispValue *table)
{
    uint32_t test, count;
    if (!module_get(&in, &test) || !module_get(&in, &count)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        LispValue key, value;
        if (!band_read_value(load, &in, false, &key) ||
            !band_read_value(load, &in, false, &value) ||
            !lisp_hash_restore_entry(load->world, table, key, value)) {
            return false;
        }
    }
    return true;
}

bool band_validate_object(BandLoad *load, const BandRecord *record, LispValue identity)
{
    LispWorld *world = load->world;
    uint32_t kind = record->kind;
    LispValue *value = lisp_object(world, identity, kind);
    if (kind == MODULE_CONS) {
        return true;
    }
    if (value == NULL) {
        return false;
    }
    switch (kind) {
    case LISP_SYMBOL:
        return basic_symbol(world, identity, value);
    case LISP_CLOSURE:
        return closure_type(world, value);
    case LISP_STRUCT_DESCRIPTOR:
        return structure_type(world, value);
    case LISP_STRUCT:
        return structure_value(world, value);
    case LISP_NATIVE_CODE:
        return validate_code(load, value);
    case LISP_HASH:
        return restore_hash(load, record->data, value);
    case LISP_BUILTIN:
        return lisp_builtin_named(world, value[0]);
    case LISP_METHOD_BODY:
        return valid_methods(world, value[0]);
    case LISP_CONDITION:
        return symbol_type(world, value[0]) && has_kind(world, value[1], LISP_STRING) &&
               (value[2] == LISP_NIL || has_kind(world, value[2], LISP_VECTOR));
    default:
        return true;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
