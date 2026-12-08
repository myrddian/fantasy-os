/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "value_model.h"

#include <stdlib.h>

/* The function with its held values in temporaries (value_model.h): after each held first copy,
 * DUP; STL temp, and in place of each held use, LDL temp. */

int value_rewrite_room(const StackFunction *f, const ValuePlan *plan)
{
    return f->end - f->begin + 2 * plan->source_count + 1;
}

/* The frame offset of temporary t. */
static uint32_t temp_offset(int32_t temp_base, int t)
{
    return (uint32_t)(temp_base - 4 * t);
}

static Insn plain(Op op, OperandKind kind, uint32_t imm)
{
    Insn in = {0};

    in.op = op;
    in.kind = kind;
    in.imm = imm;
    in.ref = -1;
    return in;
}

/* Fills use_at and source_at, indexed from f->begin, with the held uses and groups or -1. */
static void index_plan(const StackFunction *f, const ValuePlan *plan, int *use_at, int *source_at)
{
    int count = f->end - f->begin;
    int k;

    for (k = 0; k < count; k++) {
        use_at[k] = -1;
        source_at[k] = -1;
    }
    for (k = 0; k < plan->use_count; k++) {
        const ValueUse *use = &plan->uses[k];

        if (use->live && plan->groups[use->group].temp >= 0) {
            use_at[use->start - f->begin] = k;
        }
    }
    for (k = 0; k < plan->source_count; k++) {
        if (plan->groups[plan->sources[k].group].temp >= 0) {
            source_at[plan->sources[k].at - f->begin] = plan->sources[k].group;
        }
    }
}

int value_rewrite(const StackFunction *f, const ValuePlan *plan, int32_t temp_base, Insn *out)
{
    const Insn *code = f->image->code;
    int count = f->end - f->begin;
    int *use_at = malloc((size_t)count * sizeof *use_at);
    int *source_at = malloc((size_t)count * sizeof *source_at);
    int n = 0;
    int i;

    if (use_at == NULL || source_at == NULL) {
        abort();
    }
    index_plan(f, plan, use_at, source_at);
    for (i = f->begin; i < f->end; i++) {
        int use = use_at[i - f->begin];
        int group = source_at[i - f->begin];

        if (use >= 0) {
            const ValueUse *u = &plan->uses[use];

            out[n++] = plain(OP_LDL, OPND_IMM, temp_offset(temp_base, plan->groups[u->group].temp));
            i = u->end;
            continue;
        }
        out[n++] = code[i];
        if (group >= 0) {
            out[n++] = plain(OP_DUP, OPND_NONE, 0);
            out[n++] = plain(OP_STL, OPND_IMM, temp_offset(temp_base, plan->groups[group].temp));
        }
    }
    free(use_at);
    free(source_at);
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
