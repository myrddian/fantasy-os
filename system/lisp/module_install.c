/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

#include <kernel.h>
#include <stdlib.h>
#include <string.h>

typedef struct Definition {
    LispValue symbol;
    uint32_t first, count, arguments, slots, kind, captures;
    LispValue params;
} Definition;

static bool next_definition(LispWorld *world, LispValue *remaining, Definition *out)
{
    LispValue definition, value;
    if (!lisp_take(world, remaining, &definition) ||
        !lisp_take(world, &definition, &out->symbol) ||
        !lisp_take(world, &definition, &value) || !module_natural(value, &out->first) ||
        !lisp_take(world, &definition, &value) || !module_natural(value, &out->count) ||
        !lisp_take(world, &definition, &value) || !module_natural(value, &out->arguments) ||
        !lisp_take(world, &definition, &value) || !module_natural(value, &out->slots)) {
        return false;
    }
    out->kind = 0;
    out->params = LISP_UNBOUND;
    out->captures = 0;
    if (definition != LISP_NIL &&
        (!lisp_take(world, &definition, &value) || !module_natural(value, &out->kind))) {
        return false;
    }
    if (definition != LISP_NIL) {
        if (!lisp_take(world, &definition, &out->params)) {
            return false;
        }
        if (out->kind == 3 && out->params == LISP_TRUE) {
            out->params = LISP_UNBOUND;
        } else if (!lisp_parameters_valid(world, out->params)) {
            return false;
        }
    }
    if (definition != LISP_NIL &&
        (!lisp_take(world, &definition, &value) || !module_natural(value, &out->captures))) {
        return false;
    }
    uint32_t number;
    bool valid_symbol = lisp_bindable(world, out->symbol);
    if (out->kind == 2) {
        valid_symbol = out->symbol == LISP_NIL;
    } else if (out->kind == 3) {
        valid_symbol = module_natural(out->symbol, &number);
    }
    uint32_t argument_slots;
    return out->kind <= 3 && valid_symbol && out->count != 0 &&
           out->slots <= LISP_NATIVE_LIMIT && out->captures < out->slots &&
           out->arguments < out->slots - out->captures &&
           (out->kind == 3 || out->captures == 0) &&
           (out->params == LISP_UNBOUND ||
            (lisp_parameter_slots(world, out->params, &argument_slots) &&
             argument_slots == out->arguments)) &&
           definition == LISP_NIL;
}

static LispValue make_closure(LispWorld *world, const Definition *definition,
                              LispValue constants, LispValue templates)
{
    uint32_t mark = lisp_root_mark(world);
    LispValue descriptor = LISP_NIL;
    if (!lisp_root_push(world, &descriptor, 1)) {
        return LISP_NIL;
    }
    descriptor = lisp_alloc(world, LISP_NATIVE_CODE, LISP_CODE_FIELDS);
    LispValue *code = lisp_object(world, descriptor, LISP_NATIVE_CODE);
    LispValue closure = LISP_NIL;
    if (code != NULL) {
        code[LISP_CODE_FIRST] = definition->first;
        code[LISP_CODE_COUNT] = definition->count;
        code[LISP_CODE_ARGS] = definition->arguments;
        code[LISP_CODE_SLOTS] = definition->slots;
        code[LISP_CODE_CAPTURES] = definition->captures;
        lisp_store(world, &code[LISP_CODE_CONSTANTS], constants);
        lisp_store(world, &code[LISP_CODE_PARAMS], definition->params);
        lisp_store(world, &code[LISP_CODE_TEMPLATES], templates);
        closure = lisp_alloc(world, LISP_CLOSURE, definition->kind == 2 ? 3 : 2);
        LispValue *fields = lisp_object(world, closure, LISP_CLOSURE);
        if (fields != NULL) {
            lisp_store(world, &fields[0], descriptor);
            fields[1] = definition->kind == 2 ? 1 : 0;
            if (fields[1] != 0) {
                fields[2] = LISP_NIL;
            }
        }
    }
    lisp_root_restore(world, mark);
    return closure;
}

static bool stage_definitions(LispWorld *world, LispModule *module, LispValue constants,
                              LispValue templates, LispValue declarations, LispValue *roots, uint32_t count)
{
    uint32_t next = 0;
    for (uint32_t i = 0; i < count; i++) {
        Definition definition;
        if (!next_definition(world, &declarations, &definition) || definition.first != next ||
            definition.count > module->entry_count - next) {
            return false;
        }
        next += definition.count;
        for (uint32_t j = 0; j < i; j++) {
            if (roots[3u * j] == definition.symbol) {
                return false;
            }
        }
        lisp_store(world, &roots[3u * i], definition.symbol);
        LispValue closure = make_closure(world, &definition, constants, templates);
        lisp_store(world, &roots[3u * i + 1u], closure);
        roots[3u * i + 2u] = lisp_fixnum((int32_t)definition.kind);
        if (world->error != NULL) {
            return false;
        }
    }
    return next == module->entry_count;
}

static bool register_templates(LispWorld *world, LispValue *templates, LispValue *roots, uint32_t count)
{
    uint32_t expected = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (lisp_number(roots[3u * i + 2u]) != 3) {
            continue;
        }
        uint32_t number;
        if (!module_natural(roots[3u * i], &number) || number != expected++) {
            return false;
        }
        LispValue *closure = lisp_object(world, roots[3u * i + 1u], LISP_CLOSURE);
        lisp_store(world, &templates[number + 1u], closure[0]);
    }
    templates[0] = expected;
    return true;
}

static bool publish(LispWorld *world, LispModule *module, LispValue constants, LispValue list)
{
    uint32_t count;
    if (!lisp_list_length(world, list, &count) || count == 0 || count > module->entry_count) {
        return false;
    }
    LispValue *roots = malloc((3u * count + 1u) * sizeof(LispValue));
    if (roots == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < 3u * count + 1u; i++) {
        roots[i] = LISP_NIL;
    }
    uint32_t mark = lisp_root_mark(world);
    bool ok = lisp_root_push(world, roots, 3u * count + 1u);
    LispValue *templates = NULL;
    if (ok) {
        lisp_store(world, &roots[3u * count], lisp_alloc(world, LISP_VECTOR, count + 1u));
        templates = lisp_object(world, roots[3u * count], LISP_VECTOR);
        ok = templates != NULL;
    }
    if (ok) {
        templates[0] = count;
        for (uint32_t i = 1; i <= count; i++) {
            templates[i] = LISP_NIL;
        }
        ok = stage_definitions(world, module, constants, roots[3u * count], list, roots, count);
    }
    if (ok) {
        ok = register_templates(world, templates, roots, count);
    }
    if (ok) {
        module->live_descriptors = count;
        module->anonymous = LISP_NIL;
        for (uint32_t i = 0; i < count; i++) {
            const LispValue *closure = lisp_object(world, roots[3u * i + 1u], LISP_CLOSURE);
            LispValue *code = lisp_object(world, closure[0], LISP_NATIVE_CODE);
            code[LISP_CODE_MODULE] = (uint32_t)module;
            uint32_t kind = (uint32_t)lisp_number(roots[3u * i + 2u]);
            if (kind == 2) {
                module->anonymous = roots[3u * i + 1u];
            } else if (kind != 3) {
                lisp_publish_function(world, roots[3u * i], roots[3u * i + 1u], kind == 1);
            }
        }
    }
    lisp_root_restore(world, mark);
    free(roots);
    return ok;
}

static bool install(LispWorld *world, LispModule *module, const ModuleView *view)
{
    uint32_t mark = lisp_root_mark(world);
    LispValue constants = LISP_NIL;
    if (!lisp_root_push(world, &constants, 1)) {
        return false;
    }
    constants = lisp_alloc(world, LISP_VECTOR, view->literal_count + 1u);
    LispValue *literal = lisp_object(world, constants, LISP_VECTOR);
    bool ok = false;
    if (literal != NULL) {
        literal[0] = view->literal_count;
        for (uint32_t i = 1; i <= view->literal_count; i++) {
            literal[i] = LISP_NIL;
        }
        ok = module_literals_read(world, view, literal + 1) &&
             module_code_load(view, literal + 1, module) &&
             publish(world, module, constants, literal[view->literal_count]);
    }
    lisp_root_restore(world, mark);
    return ok;
}

LispModule *lisp_module_install(LispWorld *world, const ModuleBuffer *buffer)
{
    ModuleView view;
    if (!module_view(buffer, &view) || !module_code_check(&view)) {
        lisp_error(world, "program-error: invalid C32M native module");
        return NULL;
    }
    LispModule *module = calloc(1, sizeof(*module));
    if (module == NULL) {
        lisp_error(world, "storage-condition: native module");
        return NULL;
    }
    module->bytes = malloc(buffer->size);
    module->length = buffer->size;
    if (module->bytes == NULL || !install(world, module, &view)) {
        if (module->code != 0) {
            PagesGive(module->code);
        }
        free(module->bytes);
        free(module);
        lisp_error(world, "program-error: cannot install C32M module");
        return NULL;
    }
    memcpy(module->bytes, buffer->bytes, buffer->size);
    return module;
}

void lisp_module_drop(LispWorld *world, const LispValue *descriptor)
{
    LispModule *module = (LispModule *)descriptor[LISP_CODE_MODULE];
    if (module != NULL && --module->live_descriptors == 0) {
        module->next = world->retired_modules;
        world->retired_modules = module;
    }
}

void lisp_module_reap(LispWorld *world)
{
    LispModule *module = world->retired_modules;
    if (module != NULL) {
        world->retired_modules = module->next;
        PagesGive(module->code);
        free(module->bytes);
        free(module);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
