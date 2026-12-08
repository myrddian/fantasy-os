/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "loop_stack.h"

#include <limits.h>
#include <stdlib.h>

/* A recognized instruction may only read or pop its own expression temporaries. The position
 * below those words stays untouched, including across joins where the depths must agree. */
typedef struct StackEffect {
    int pop;
    int push;
} StackEffect;

static int stack_effect(const Insn *in, StackEffect *effect)
{
    effect->pop = 0;
    effect->push = 0;
    switch (in->op) {
    case OP_LABEL:
    case OP_JMP:
        return 1;
    case OP_LIT:
    case OP_LDL:
    case OP_LEAL:
        effect->push = 1;
        return 1;
    case OP_DROP:
    case OP_JZ:
        effect->pop = 1;
        return 1;
    case OP_DUP:
        effect->pop = 1;
        effect->push = 2;
        return 1;
    case OP_SWAP:
        effect->pop = 2;
        effect->push = 2;
        return 1;
    case OP_OVER:
        effect->pop = 2;
        effect->push = 3;
        return 1;
    case OP_ROT:
        effect->pop = 3;
        effect->push = 3;
        return 1;
    case OP_PICK:
        if (in->kind != OPND_IMM || in->imm >= (uint32_t)(INT_MAX - 1)) {
            return 0;
        }
        effect->pop = (int)in->imm + 1;
        effect->push = effect->pop + 1;
        return 1;
    case OP_LOAD:
    case OP_LOADB:
    case OP_LOADBS:
    case OP_LOADH:
    case OP_LOADHS:
    case OP_NEG:
    case OP_NOT:
        effect->pop = 1;
        effect->push = 1;
        return 1;
    case OP_STL:
        effect->pop = 1;
        return 1;
    case OP_STORE:
    case OP_STOREB:
    case OP_STOREH:
        effect->pop = 2;
        return 1;
    case OP_ADD:
    case OP_SUB:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_ULT:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
    case OP_MUL:
    case OP_DIV:
    case OP_MOD:
    case OP_DIVU:
    case OP_MODU:
    case OP_LT:
    case OP_GT:
    case OP_LE:
        effect->pop = 2;
        effect->push = 1;
        return 1;
    default:
        return 0;
    }
}

static int valid_operand(const Insn *in)
{
    switch (in->op) {
    case OP_JMP:
    case OP_JZ:
        return loop_stack_direct_branch(in);
    case OP_LIT:
        return in->kind == OPND_IMM || in->kind == OPND_REF;
    case OP_PICK:
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
        return in->kind == OPND_IMM;
    default:
        return in->kind == OPND_NONE;
    }
}

static const char *check_operations(const LoopStackIndex *index, const LoopStackFlow *flow)
{
    const Insn *backedge = &index->image->code[flow->end - 1];
    int i;

    if (backedge->op != OP_JMP || !loop_stack_direct_branch(backedge) ||
        loop_stack_symbol_position(index, backedge->ref) != flow->begin) {
        return "missing-backedge";
    }
    for (i = flow->begin; i < flow->end; i++) {
        const Insn *in = &index->image->code[i];
        StackEffect effect;

        if (!stack_effect(in, &effect) || !valid_operand(in)) {
            return "unknown-operation";
        }
        if (loop_stack_direct_branch(in)) {
            int target = loop_stack_symbol_position(index, in->ref);

            if (target < flow->begin || target > flow->end) {
                return "unknown-exit";
            }
        }
    }
    return NULL;
}

static int queue_depth(LoopStackFlow *flow, int *queue, int *tail, int index, int depth)
{
    int *entry = &flow->depths[index - flow->begin];

    if (*entry >= 0) {
        return *entry == depth;
    }
    *entry = depth;
    queue[(*tail)++] = index;
    return 1;
}

static const char *walk_flow(const LoopStackIndex *index, LoopStackFlow *flow, int *queue)
{
    int read = 0;
    int tail = 0;

    queue_depth(flow, queue, &tail, flow->begin, 0);
    while (read < tail) {
        int i = queue[read++];
        const Insn *in = &index->image->code[i];
        int depth = flow->depths[i - flow->begin];
        StackEffect effect;

        if (i == flow->end) {
            if (depth != 0) {
                return "unbalanced-exit";
            }
            continue;
        }
        stack_effect(in, &effect);
        if (effect.pop > depth) {
            return "operand-underflow";
        }
        depth = depth - effect.pop + effect.push;
        if (depth > flow->peak) {
            flow->peak = depth;
        }
        if (loop_stack_direct_branch(in) &&
            !queue_depth(flow, queue, &tail, loop_stack_symbol_position(index, in->ref), depth)) {
            return "inconsistent-join";
        }
        if (in->op != OP_JMP && !queue_depth(flow, queue, &tail, i + 1, depth)) {
            return "inconsistent-join";
        }
    }
    if (flow->depths[flow->resume - flow->begin] != 0) {
        return "unbalanced-continue";
    }
    if (flow->depths[flow->end - flow->begin - 1] != 0) {
        return "unbalanced-backedge";
    }
    if (flow->depths[flow->end - flow->begin] < 0) {
        return "unreachable-exit";
    }
    return NULL;
}

const char *loop_stack_flow(const LoopStackIndex *index, const LoopStackRegion *region,
                            LoopStackFlow *flow)
{
    const char *failure;
    int entries;
    int *queue;
    int i;

    flow->begin = loop_stack_symbol_position(index, region->header);
    flow->resume = loop_stack_symbol_position(index, region->resume);
    flow->end = loop_stack_symbol_position(index, region->exit);
    flow->peak = 0;
    flow->depths = NULL;
    if (region->function_begin < 0 || region->function_end > index->image->count ||
        flow->begin <= region->function_begin || flow->resume <= flow->begin ||
        flow->end <= flow->resume || flow->end >= region->function_end) {
        return "invalid-region";
    }
    failure = loop_stack_entries(index, region, flow);
    if (failure != NULL) {
        return failure;
    }
    failure = check_operations(index, flow);
    if (failure != NULL) {
        return failure;
    }

    entries = flow->end - flow->begin + 1;
    flow->depths = malloc((size_t)entries * sizeof *flow->depths);
    queue = malloc((size_t)entries * sizeof *queue);
    if (flow->depths == NULL || queue == NULL) {
        abort();
    }
    for (i = 0; i < entries; i++) {
        flow->depths[i] = -1;
    }
    failure = walk_flow(index, flow, queue);
    free(queue);
    if (failure != NULL) {
        free(flow->depths);
        flow->depths = NULL;
    }
    return failure;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
