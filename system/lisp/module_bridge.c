/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"
#include "primitive_slots.h"

static LispValue read_global(LispWorld *world, const LispFrame *frame, LispValue name)
{
    return lisp_lookup(world, name, lisp_native_interpreted_env(world, frame));
}

static void write_global(LispWorld *world, LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_assign(world, name, lisp_native_interpreted_env(world, frame), value);
    }
}

static LispValue read_function(LispWorld *world, const LispFrame *frame, LispValue name)
{
    (void)frame;
    return lisp_function(world, name);
}

static LispValue return_list(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue primary = lisp_native_read_slot(world, frame, slot);
    LispValue values = frame->values_slot == slot ? frame->values : LISP_UNBOUND;
    return lisp_values_list(world, primary, values);
}

static void primary_value(LispWorld *world, LispFrame *frame)
{
    (void)world;
    frame->values_slot = LISP_NO_SLOT;
    frame->values = LISP_UNBOUND;
}

static LispValue read_special(LispWorld *world, const LispFrame *frame, LispValue name)
{
    (void)frame;
    return lisp_lookup_dynamic(world, name);
}

static void write_special(LispWorld *world, const LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_assign_dynamic(world, name, value);
    }
}

static void bind_special(LispWorld *world, const LispFrame *frame, LispValue name, uint32_t slot)
{
    LispValue value = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_bind_dynamic(world, name, value);
    }
}

static void save_specials(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    lisp_native_write_slot(world, frame, slot, world->specials);
}

static void restore_specials(LispWorld *world, LispFrame *frame, uint32_t slot)
{
    LispValue environment = lisp_native_read_slot(world, frame, slot);
    if (world->error == NULL) {
        lisp_store(world, &world->specials, environment);
    }
}

static uint32_t store_next(LispWorld *world, LispFrame *frame, uint32_t destination,
                           LispValue value, uint32_t resume)
{
    lisp_native_write_slot(world, frame, destination, value);
    if (world->error != NULL) {
        return LISP_ERROR;
    }
    if (resume >= frame->entry_count) {
        return lisp_native_next(world, frame, resume);
    }
    frame->continuation = resume;
    return LISP_NEXT;
}

static uint32_t copy_lexical_next(LispWorld *world, LispFrame *frame, uint32_t source,
                                  uint32_t destination, uint32_t resume)
{
    LispValue value = lisp_native_read_lexical(world, frame, source);
    return world->error == NULL ? store_next(world, frame, destination, value, resume) : LISP_ERROR;
}

static uint32_t call_named(LispWorld *world, LispProcess *process, LispFrame *frame,
                           uint32_t target, LispValue name, uint32_t first, uint32_t count,
                           uint32_t result, uint32_t resume)
{
    uint32_t action = lisp_native_call(world, process, frame, target, first, count, result, resume);
    if (action == LISP_CALL) {
        lisp_native_write_slot(world, frame, target, name);
    }
    return action;
}

static uint32_t prepare_argument_pair(LispWorld *world, LispFrame *frame, uint32_t destination,
                                      uint32_t sources, LispValue left, LispValue right, uint32_t resume)
{
    if (sources > 3u || destination >= frame->slot_count || frame->slot_count - destination < 2u) {
        lisp_error(world, "program-error: invalid native argument pair");
        return LISP_ERROR;
    }
    if ((sources & 1u) != 0) {
        left = lisp_native_read_lexical(world, frame, left);
        if (world->error != NULL) {
            return LISP_ERROR;
        }
    }
    lisp_native_write_slot(world, frame, destination, left);
    if (world->error != NULL) {
        return LISP_ERROR;
    }
    if ((sources & 2u) != 0) {
        right = lisp_native_read_lexical(world, frame, right);
        if (world->error != NULL) {
            return LISP_ERROR;
        }
    }
    return store_next(world, frame, destination + 1u, right, resume);
}

/* Tests run after both argument expressions have completed. The fallback
 * entry performs an ordinary call using those same rooted arguments. */
static uint32_t predicate_next(LispWorld *world, LispFrame *frame, LispValue name, uint32_t first,
                               uint32_t yes, uint32_t no, uint32_t fallback)
{
    if (first >= frame->slot_count || frame->slot_count - first < 2u) {
        lisp_error(world, "program-error: invalid predicate arguments");
        return LISP_ERROR;
    }
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND) {
        return lisp_native_next(world, frame, fallback);
    }
    enum FastPrimitive op = lisp_cached_primitive(symbol);
    LispValue left = frame->slots[first], right = frame->slots[first + 1u];
    bool truth;
    if (op == FAST_EQ) {
        truth = left == right;
    } else if (op >= FAST_LT && op <= FAST_NUMEQ && ((left | right) & 3u) == 0) {
        truth = lisp_fixnum_relation(op, (int32_t)left, (int32_t)right);
    } else {
        return lisp_native_next(world, frame, fallback);
    }
    frame->values = LISP_UNBOUND;
    frame->values_slot = LISP_NO_SLOT;
    return lisp_native_next(world, frame, truth ? yes : no);
}

/* The validator pairs bridge 24 with CAR and 25 with CDR. The ordinary call
 * operands remain available on every fallback, including function redefinition. */
static uint32_t call_pair_field(LispWorld *world, LispProcess *process, LispFrame *frame,
                                uint32_t target, LispValue name, uint32_t first, uint32_t count,
                                uint32_t result, uint32_t resume, bool rest)
{
#ifndef LISP_HOST_COMPILER
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol != NULL && symbol[LISP_SYM_FUNCTION] == LISP_UNBOUND && count == 1 &&
        first < frame->slot_count &&
        lisp_cached_primitive(symbol) == (rest ? FAST_CDR : FAST_CAR)) {
        LispValue v = frame->slots[first];
        if (v == LISP_NIL || (lisp_pair(world, v) != NULL &&
                              __builtin_rdctx(8) == world->pair_base && v <= __builtin_rdctx(9))) {
            if (v != LISP_NIL) {
                const uint8_t *pc;
                if (frame->continuation + 1u < frame->entry_count) {
                    pc = (const uint8_t *)frame->entries[frame->continuation + 1u] - 4;
                } else {
                    pc = (const uint8_t *)frame->entries[frame->continuation];
                    for (uint32_t i = 0; i < 6; i++) {
                        pc += pc[0] == MODULE_PREFIX ? MODULE_LONG : MODULE_SLOT;
                    }
                    pc += MODULE_LONG;
                }
                typedef LispValue (*Project)(LispValue);
                Project read_field = (Project)pc;
                v = read_field(v);
            }
            if (store_next(world, frame, result, v, resume) != LISP_NEXT) {
                return LISP_ERROR;
            }
            frame->values = LISP_UNBOUND;
            frame->values_slot = result;
            return LISP_NEXT;
        }
    }
#else
    (void)rest;
#endif
    return call_named(world, process, frame, target, name, first, count, result, resume);
}
static uint32_t compiled_car(LispWorld *w, LispProcess *p, LispFrame *f, uint32_t target,
                             LispValue name, uint32_t first, uint32_t n, uint32_t dest,
                             uint32_t next)
{
    return call_pair_field(w, p, f, target, name, first, n, dest, next, false);
}
static uint32_t compiled_cdr(LispWorld *w, LispProcess *p, LispFrame *f, uint32_t target,
                             LispValue name, uint32_t first, uint32_t n, uint32_t dest,
                             uint32_t next)
{
    return call_pair_field(w, p, f, target, name, first, n, dest, next, true);
}

uint32_t module_bridge(uint32_t ordinal)
{
    switch (ordinal) {
    case 0:
        return (uint32_t)lisp_native_read_slot;
    case 1:
        return (uint32_t)lisp_native_write_slot;
    case MODULE_BRIDGE_NEXT:
        return (uint32_t)lisp_native_next;
    case MODULE_BRIDGE_CALL:
        return (uint32_t)lisp_native_call;
    case MODULE_BRIDGE_RETURN:
        return (uint32_t)lisp_native_return;
    case 5:
        return (uint32_t)read_global;
    case 6:
        return (uint32_t)write_global;
    case 7:
        return (uint32_t)read_function;
    case 8:
        return (uint32_t)return_list;
    case 9:
        return (uint32_t)lisp_native_read_lexical;
    case 10:
        return (uint32_t)lisp_native_write_lexical;
    case 11:
        return (uint32_t)lisp_native_make_closure;
    case 12:
        return (uint32_t)primary_value;
    case 13:
        return (uint32_t)read_special;
    case 14:
        return (uint32_t)write_special;
    case 15:
        return (uint32_t)bind_special;
    case 16:
        return (uint32_t)save_specials;
    case 17:
        return (uint32_t)restore_specials;
    case 18:
        return (uint32_t)lisp_native_implicit_key;
    case 19:
        return (uint32_t)lisp_native_dolist_next;
    case MODULE_BRIDGE_STORE_NEXT:
        return (uint32_t)store_next;
    case MODULE_BRIDGE_COPY_LEXICAL_NEXT:
        return (uint32_t)copy_lexical_next;
    case MODULE_BRIDGE_CALL_NAMED:
        return (uint32_t)call_named;
    case MODULE_BRIDGE_CAR:
        return (uint32_t)compiled_car;
    case MODULE_BRIDGE_CDR:
        return (uint32_t)compiled_cdr;
    case MODULE_BRIDGE_PREDICATE:
        return (uint32_t)predicate_next;
    case MODULE_BRIDGE_ARGUMENT_PAIR:
        return (uint32_t)prepare_argument_pair;
    default:
        return 0;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
