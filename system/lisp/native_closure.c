/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "module.h"
#include "transfer.h"

LispValue *lisp_native_descriptor(LispWorld *world, LispValue closure)
{
    const LispValue *fields = lisp_object(world, closure, LISP_CLOSURE);
    return fields == NULL ? NULL : lisp_object(world, fields[0], LISP_NATIVE_CODE);
}

/* An explicitly compiled form inherits its interpreted lexical frame.
 * Nested templates carry that environment after their native capture cells. */
LispValue lisp_native_interpreted_env(LispWorld *world, const LispFrame *frame)
{
    const LispValue *closure = lisp_object(world, frame->closure, LISP_CLOSURE);
    const LispValue *code = lisp_native_descriptor(world, frame->closure);
    if (code == NULL || closure[1] <= code[LISP_CODE_CAPTURES]) {
        return LISP_NIL;
    }
    return closure[2u + code[LISP_CODE_CAPTURES]];
}

static LispValue *lexical_cell(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    return lisp_object(world, value, LISP_CELL);
}

LispValue lisp_native_read_lexical(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    const LispValue *cell = lisp_object(world, value, LISP_CELL);
    return cell == NULL ? value : cell[0];
}

void lisp_native_write_lexical(LispWorld *world, LispFrame *frame, uint32_t slot, uint32_t source)
{
    const LispValue value = lisp_native_read_slot(world, frame, source);
    LispValue *cell = lexical_cell(world, frame, slot);
    if (world->error != NULL) {
        return;
    }
    if (cell == NULL) {
        lisp_native_write_slot(world, frame, slot, value);
    } else {
        lisp_store(world, &cell[0], value);
    }
}

LispValue lisp_native_implicit_key(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    if (frame->scope == LISP_NIL) {
        if (slot >= frame->slot_count) {
            return lisp_error(world, "program-error: invalid function block slot");
        }
        LispValue key = lisp_control_token(world);
        if (world->error == NULL) {
            lisp_store(world, &frame->scope, key);
            lisp_native_write_slot(world, frame, slot, key);
        }
    }
    return frame->scope;
}

static LispValue ensure_cell(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue old = lisp_native_read_slot(world, frame, slot);
    if (world->error != NULL || lisp_object(world, old, LISP_CELL) != NULL) {
        return old;
    }
    LispValue value = lisp_alloc(world, LISP_CELL, 1);
    LispValue *cell = lisp_object(world, value, LISP_CELL);
    if (cell != NULL) {
        lisp_store(world, &cell[0], old);
        lisp_native_write_slot(world, frame, slot, value);
    }
    return value;
}

LispValue lisp_native_make_closure(LispWorld *world, LispFrame *frame, uint32_t index, LispValue slots)
{
    const LispValue *parent = lisp_native_descriptor(world, frame->closure);
    const LispValue *templates = parent == NULL ? NULL :
        lisp_object(world, parent[LISP_CODE_TEMPLATES], LISP_VECTOR);
    if (templates == NULL || index >= templates[0]) {
        return lisp_error(world, "program-error: invalid native closure template");
    }
    LispValue code = templates[index + 1u];
    const LispValue *descriptor = lisp_object(world, code, LISP_NATIVE_CODE);
    uint32_t count;
    if (descriptor == NULL || !lisp_list_length(world, slots, &count) ||
        count != descriptor[LISP_CODE_CAPTURES]) {
        return lisp_error(world, "program-error: invalid native closure captures");
    }
    LispValue environment = lisp_native_interpreted_env(world, frame);
    uint32_t fields_count = count + (environment == LISP_NIL ? 0u : 1u);
    uint32_t mark = lisp_root_mark(world);
    LispValue value = LISP_NIL;
    if (!lisp_root_push(world, &value, 1)) {
        return LISP_NIL;
    }
    value = lisp_alloc(world, LISP_CLOSURE, fields_count + 2u);
    LispValue *fields = lisp_object(world, value, LISP_CLOSURE);
    if (fields == NULL) {
        lisp_root_restore(world, mark);
        return LISP_NIL;
    }
    lisp_store(world, &fields[0], code);
    fields[1] = fields_count;
    if (environment != LISP_NIL) {
        lisp_store(world, &fields[2u + count], environment);
    }
    for (uint32_t i = 0; i < count; i++) {
        LispValue slot;
        uint32_t source;
        lisp_take(world, &slots, &slot);
        const LispValue *owner = lisp_pair(world, slot);
        if (owner != NULL && owner[1] == LISP_NIL) {
            slot = owner[0];
        } else {
            owner = NULL;
        }
        if (!module_natural(slot, &source)) {
            lisp_error(world, "program-error: invalid native capture slot");
            break;
        }
        if (owner != NULL) {
            lisp_native_implicit_key(world, frame, source);
        }
        LispValue capture = ensure_cell(world, frame, source);
        if (world->error != NULL) {
            break;
        }
        lisp_store(world, &fields[i + 2u], capture);
    }
    lisp_root_restore(world, mark);
    return world->error == NULL ? value : LISP_NIL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
