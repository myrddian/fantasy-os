/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

/* Every route reaching the preheader executes this store: there is no entry label between
 * the store and the loop. A named parameter already has its store in the argument prologue. */
static int initialized(const Insn *code, const LoopStackRegion *region, const LoopStackFlow *flow,
                       const Obj *local, uint32_t slot)
{
    int i;

    if (local->is_param) {
        return 1;
    }
    for (i = flow->begin - 1; i > region->function_begin; i--) {
        const Insn *in = &code[i];

        if (in->op == OP_LABEL || in->op == OP_JMP || in->op == OP_JZ || in->op == OP_RET ||
            in->op == OP_HALT || in->op == OP_WORD) {
            return 0;
        }
        if (loop_stack_slot_op(in, OP_STL, slot)) {
            return 1;
        }
    }
    return 0;
}

static const char *check_local(const Insn *code, const LoopStackRegion *region,
                               const LoopStackFlow *flow, LoopStackCandidate *candidate)
{
    uint32_t slot = (uint32_t)candidate->slot;
    int i;

    for (i = region->function_begin; i < region->function_end; i++) {
        if (loop_stack_slot_op(&code[i], OP_LEAL, slot)) {
            return "frame-address-escapes";
        }
    }
    for (i = flow->begin; i < flow->end; i++) {
        if (loop_stack_slot_op(&code[i], OP_LDL, slot)) {
            if (flow->depths[i - flow->begin] >= 0) {
                candidate->reads++;
            }
        } else if (loop_stack_slot_op(&code[i], OP_STL, slot)) {
            if (!loop_stack_slot_update(code, flow, i - 3, slot)) {
                return "unsupported-write";
            }
            candidate->writes++;
        }
    }
    if (!initialized(code, region, flow, candidate->object, slot)) {
        return "no-dominating-initialization";
    }
    return NULL;
}

static int scalar_candidate(const Obj *obj)
{
    return obj->is_local && obj->name != NULL && type_is_integer(obj->type) &&
           obj->type->size == 4 && !obj->type->is_volatile;
}

static int reads_slot(const Insn *code, const LoopStackFlow *flow, uint32_t slot)
{
    int i;

    for (i = flow->begin; i < flow->end; i++) {
        if (flow->depths[i - flow->begin] >= 0 && loop_stack_slot_op(&code[i], OP_LDL, slot)) {
            return 1;
        }
    }
    return 0;
}

const char *loop_stack_candidate(const Image *image, const LoopStackRegion *region,
                                 const LoopStackFlow *flow, const int32_t *slots,
                                 LoopStackCandidate *choice)
{
    const Obj *fn = region->function;
    const Obj *local;
    const char *failure = "no-integer-local";

    if (fn->linkage != LINK_INTERNAL || fn->def_runtime || fn->is_interrupt ||
        !fn->type->is_prototype || fn->type->is_variadic) {
        return "function-convention";
    }
    if (region->raw_native || region->unsafe_memory) {
        return region->raw_native ? "raw-native" : "unproven-memory";
    }
    if (region->nested) {
        return "nested-loop";
    }
    choice->object = NULL;
    choice->reads = 0;
    for (local = fn->locals; local != NULL; local = local->next) {
        LoopStackCandidate next;
        const char *reason;

        if (!scalar_candidate(local) || !reads_slot(image->code, flow, (uint32_t)slots[local->id])) {
            continue;
        }
        next.object = local;
        next.slot = slots[local->id];
        next.reads = 0;
        next.writes = 0;
        reason = check_local(image->code, region, flow, &next);
        if (reason != NULL) {
            failure = reason;
        } else if (next.reads > choice->reads) {
            *choice = next;
        }
    }
    return choice->object == NULL ? failure : NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
