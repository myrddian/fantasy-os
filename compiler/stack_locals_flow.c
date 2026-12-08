/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "stack_locals.h"

#include <stdlib.h>

/* The depth of a function's expression temporaries at each of its instructions, counted from the
 * words its caller pushed. Every instruction must have a known stack effect, every join must see
 * one depth and each return must leave exactly the result above the function's part. */

/* The deepest loop nesting that still raises a use's weight. */
#define LOOP_WEIGHT_LEVELS 4

static StackFlow simple_effect(const Insn *in, int *pop, int *push)
{
    switch (in->op) {
    case OP_LABEL:
    case OP_NOP:
    case OP_EI:
    case OP_DI:
    case OP_WAITIRQ:
    case OP_LEAVE: return FLOW_NEXT;
    case OP_LIT:
    case OP_LDL:
    case OP_LEAL: *push = 1; return FLOW_NEXT;
    case OP_STL:
    case OP_DROP: *pop = 1; return FLOW_NEXT;
    case OP_DUP: *pop = 1; *push = 2; return FLOW_NEXT;
    case OP_SWAP: *pop = 2; *push = 2; return FLOW_NEXT;
    case OP_OVER: *pop = 2; *push = 3; return FLOW_NEXT;
    case OP_ROT: *pop = 3; *push = 3; return FLOW_NEXT;
    case OP_LOAD:
    case OP_LOADB:
    case OP_LOADBS:
    case OP_LOADH:
    case OP_LOADHS:
    case OP_NEG:
    case OP_NOT: *pop = 1; *push = 1; return FLOW_NEXT;
    case OP_STORE:
    case OP_STOREB:
    case OP_STOREH: *pop = 2; return FLOW_NEXT;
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
    case OP_LE: *pop = 2; *push = 1; return FLOW_NEXT;
    case OP_JZ: *pop = 1; return FLOW_BRANCH;
    case OP_JMP: return FLOW_JUMP;
    case OP_JMPI: *pop = 1; return FLOW_TABLE;
    case OP_RET:
    case OP_HALT: return FLOW_END;
    default: return FLOW_UNKNOWN;
    }
}

/* Context codes 0 to 6 are the stack and frame registers, which this pass moves. */
#define FIRST_PLAIN_CONTEXT 7u

StackFlow stack_locals_effect(const Insn *in, int *pop, int *push)
{
    uint32_t depth = in->imm;

    *pop = 0;
    *push = 0;
    /* STACKROOM observes both stack pointers before it pushes its result. */
    if (in->fixed || in->op == OP_STACKROOM) {
        return FLOW_UNKNOWN;
    }
    if (in->effect && in->op != OP_RDCTX && in->op != OP_WRCTX) {
        *pop = in->pop;
        *push = in->push;
        return in->op == OP_HALT ? FLOW_END : FLOW_NEXT;
    }
    switch (in->op) {
    case OP_PICK:
    case OP_XCH:
    case OP_PUT:
        if (in->kind != OPND_IMM || depth > STACK_LOCALS_NEAR) {
            return FLOW_UNKNOWN;
        }
        *pop = (int)depth + 1;
        *push = in->op == OP_PICK ? *pop + 1 : in->op == OP_XCH ? *pop : *pop - 1;
        return FLOW_NEXT;
    case OP_RDCTX: *push = 1; return depth >= FIRST_PLAIN_CONTEXT ? FLOW_NEXT : FLOW_UNKNOWN;
    case OP_WRCTX: *pop = 1; return depth >= FIRST_PLAIN_CONTEXT ? FLOW_NEXT : FLOW_UNKNOWN;
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
        if (in->kind != OPND_IMM) {
            return FLOW_UNKNOWN;
        }
        break;
    case OP_JMP:
    case OP_JZ:
        if (in->kind != OPND_REF || in->imm != 0) {
            return FLOW_UNKNOWN;
        }
        break;
    case OP_CALL:
    case OP_CALLI: return FLOW_UNKNOWN; /* a call without a recorded stack effect */
    default: break;
    }
    return simple_effect(in, pop, push);
}

static int target(const StackFunction *f, int ref)
{
    return ref >= 0 && ref < f->image->sym_count ? f->labels[ref] : -1;
}

/* The JMPI of a switch table is `LIT table; ADD; LOAD; JMPI` (codegen_switch.c), and the words
 * after the table's label in this function name the case labels. */
int stack_locals_table(const StackFunction *f, int i)
{
    const Insn *code = f->image->code;
    const Insn *lit = &code[i - 3];
    int at;

    if (i - 3 <= f->begin || lit->op != OP_LIT || lit->kind != OPND_REF || lit->imm != 0 ||
        code[i - 2].op != OP_ADD || code[i - 1].op != OP_LOAD) {
        return -1;
    }
    at = target(f, lit->ref);
    if (at < 0 || at + 1 >= f->end || code[at + 1].op != OP_WORD) {
        return -1;
    }
    return at + 1;
}

typedef struct Walk {
    StackFunction *f;
    int *queue;
    int tail;
} Walk;

static int visit(Walk *w, int at, int depth)
{
    int *entry;

    if (at <= w->f->begin || at >= w->f->end) {
        return 0;
    }
    entry = &w->f->depth[at - w->f->begin];
    if (*entry >= 0) {
        return *entry == depth;
    }
    *entry = depth;
    w->queue[w->tail++] = at;
    return 1;
}

static int visit_table(Walk *w, int i, int depth)
{
    const Insn *code = w->f->image->code;
    int k = stack_locals_table(w->f, i);

    if (k < 0) {
        return 0;
    }
    for (; k < w->f->end && code[k].op == OP_WORD; k++) {
        if (code[k].kind != OPND_REF || code[k].imm != 0 || !visit(w, target(w->f, code[k].ref), depth)) {
            return 0;
        }
    }
    return 1;
}

/* A return is LEAVE then RET, with exactly the result above the function's part. */
static int valid_end(const StackFunction *f, int i, int depth)
{
    const Insn *code = f->image->code;

    if (code[i].op == OP_LEAVE) {
        return depth == f->result_words && i + 1 < f->end && code[i + 1].op == OP_RET;
    }
    return code[i].op != OP_RET || code[i - 1].op == OP_LEAVE;
}

static const char *step(Walk *w, int i)
{
    StackFunction *f = w->f;
    const Insn *in = &f->image->code[i];
    int depth = f->depth[i - f->begin];
    int pop;
    int push;
    StackFlow flow = stack_locals_effect(in, &pop, &push);

    if (flow == FLOW_UNKNOWN || in->op == OP_WORD) {
        return "unknown-operation";
    }
    if (pop > depth) {
        return "operand-underflow";
    }
    if (!valid_end(f, i, depth)) {
        return "unbalanced-return";
    }
    depth = depth - pop + push;
    if (depth > f->peak) {
        f->peak = depth;
    }
    if ((flow == FLOW_JUMP || flow == FLOW_BRANCH) && !visit(w, target(f, in->ref), depth)) {
        return "inconsistent-join";
    }
    if (flow == FLOW_TABLE && !visit_table(w, i, depth)) {
        return "unknown-table";
    }
    if ((flow == FLOW_NEXT || flow == FLOW_BRANCH) && !visit(w, i + 1, depth)) {
        return "inconsistent-join";
    }
    return NULL;
}

/* Each backward branch closes a loop over the entries from its target. */
static void loop_weights(StackFunction *f)
{
    const Insn *code = f->image->code;
    int count = f->end - f->begin;
    int nest = 0;
    int i;

    for (i = 0; i < count; i++) {
        f->loop[i] = 0;
    }
    for (i = f->begin + 1; i < f->end; i++) {
        int to = (code[i].op == OP_JMP || code[i].op == OP_JZ) && f->depth[i - f->begin] >= 0
                     ? target(f, code[i].ref)
                     : -1;

        if (to > f->begin && to <= i) {
            f->loop[to - f->begin]++;
            if (i + 1 < f->end) {
                f->loop[i + 1 - f->begin]--;
            }
        }
    }
    for (i = 0; i < count; i++) {
        nest += (int)f->loop[i];
        f->loop[i] = 1u << (3 * (nest < LOOP_WEIGHT_LEVELS ? nest : LOOP_WEIGHT_LEVELS));
    }
}

const char *stack_locals_flow(StackFunction *f)
{
    int count = f->end - f->begin;
    const char *failure = NULL;
    Walk w;
    int i;

    f->depth = malloc((size_t)count * sizeof *f->depth);
    f->loop = malloc((size_t)count * sizeof *f->loop);
    w.queue = malloc((size_t)count * sizeof *w.queue);
    if (f->depth == NULL || f->loop == NULL || w.queue == NULL) {
        abort();
    }
    for (i = 0; i < count; i++) {
        f->depth[i] = -1;
    }
    w.f = f;
    w.tail = 0;
    f->peak = f->arg_words;
    visit(&w, f->begin + 1, f->arg_words);
    for (i = 0; i < w.tail && failure == NULL; i++) {
        failure = step(&w, w.queue[i]);
    }
    free(w.queue);
    if (failure == NULL) {
        loop_weights(f);
    }
    return failure;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
