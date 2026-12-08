/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "value_guides.h"

#include <stdlib.h>
#include <string.h>

/* Which values are held and in which temporary (value_model.h). The guides weigh each group. A
 * group with a first copy inside a use of another goes, since that use's instructions go. The
 * groups are then given temporaries, the largest benefit first, sharing one where their spans
 * from the first first copy to the last use do not overlap. Every path through the code runs
 * forward (value_blocks.c), so the span holds the temporary on all of them. */

/* The switch dispatch `LIT table; ADD; LOAD; JMPI` must stay whole for the flow to read it. */
static int before_table(const StackFunction *f, int i)
{
    int k;

    for (k = i + 1; k <= i + 3 && k < f->end; k++) {
        if (f->image->code[k].op == OP_JMPI) {
            return 1;
        }
    }
    return 0;
}

static int weight_at(const StackFunction *f, int i)
{
    return (int)f->loop[i - f->begin];
}

/* Whether the code between a jump at j and its target at to, which the use lies past, leaves the
 * function or jumps beyond the use: an early return, a break or a goto out. The use then runs only
 * on the paths that take the jump. */
static int exits_before(const StackFunction *f, const int *label, int j, int to, int start)
{
    const Insn *code = f->image->code;
    int i;

    for (i = j + 1; i < to; i++) {
        Op op = code[i].op;

        if (op == OP_RET || op == OP_IRET || op == OP_HALT) {
            return 1;
        }
        if (op == OP_JMP && (code[i].kind != OPND_REF || code[i].ref < 0 ||
                             label[code[i].ref] < 0 || label[code[i].ref] > start)) {
            return 1;
        }
    }
    return 0;
}

/* The forward jumps between a first copy at source and a use at start that the use may be
 * skipped by: a jump to past the use, or one to before it that skips an early exit. A diamond
 * whose join the code has reached before the use is not counted. Measured against counting only
 * jumps past the use (perf log, "cons32cc phase 2, step 1"), the early exits take the Lisp REPL
 * form from 32.50 to 31.10 million clocks, and cost DUEL's ELF check 3.5 % outside its
 * inner loop and 0.6 % of the loader bench, whose checks' early returns are rarely taken.
 * Counting every conditional branch, as phase 1 did, loses the joins' gains on the console. */
static int branches_between(const StackFunction *f, const int *label, int source, int start)
{
    const Insn *code = f->image->code;
    int branches = 0;
    int i;

    for (i = source + 1; i < start; i++) {
        int to = -1;

        if ((code[i].op == OP_JZ || code[i].op == OP_JMP) && code[i].kind == OPND_REF &&
            code[i].ref >= 0) {
            to = label[code[i].ref];
        }
        branches += to > start || (code[i].op == OP_JZ && to > i && exits_before(f, label, i, to, start));
    }
    return branches;
}

/* The position of each label of the function, by symbol, or -1 for any other symbol. */
static int *label_positions(const StackFunction *f)
{
    const Insn *code = f->image->code;
    int *label = malloc((size_t)(f->image->sym_count > 0 ? f->image->sym_count : 1) * sizeof *label);
    int i;

    if (label == NULL) {
        abort();
    }
    for (i = 0; i < f->image->sym_count; i++) {
        label[i] = -1;
    }
    for (i = f->begin; i < f->end; i++) {
        if (code[i].op == OP_LABEL && code[i].ref >= 0 && code[i].ref < f->image->sym_count) {
            label[code[i].ref] = i;
        }
    }
    return label;
}

/* The latest first copy of the group before position at, or the first when it has none. */
static int source_before(const ValuePlan *p, int group, int at)
{
    int best = p->groups[group].source;
    int k;

    if (p->groups[group].sources == 1) {
        return best;
    }
    for (k = 0; k < p->source_count; k++) {
        if (p->sources[k].group == group && p->sources[k].at < at && p->sources[k].at > best) {
            best = p->sources[k].at;
        }
    }
    return best;
}

/* The locals the stack-locals pass would open for free by their first store (stack_locals_open.c)
 * that a first copy at source stops it opening: the opening ends at the first store of a slot
 * that is not the statement's whole value, which DUP; STL is, and the STLs of whole statements
 * after it, up to the first branch or label, would open their locals. */
static int opening_lost(const StackFunction *f, int source)
{
    const Insn *code = f->image->code;
    int lost = 0;
    int i;

    for (i = f->begin + 1; i < f->end && f->depth[i - f->begin] >= 0; i++) {
        Op op = code[i].op;

        if (op == OP_LABEL || op == OP_JMP || op == OP_JZ || op == OP_JMPI || op == OP_LEAVE ||
            op == OP_RET || op == OP_HALT) {
            break;
        }
        if (i > source && op == OP_STL && f->depth[i - f->begin] == 1) {
            lost++;
        }
    }
    return i > source ? lost : 0;
}

/* temp is -2 while a group may still be held and -1 once it will not be. A group costs what its
 * dearest first copy does, since each path runs only one of them. */
static void weigh(const StackFunction *f, ValuePlan *p)
{
    const Insn *code = f->image->code;
    int *label = label_positions(f);
    int k;

    for (k = 0; k < p->group_count; k++) {
        p->groups[k].cost = 0;
        p->groups[k].temp = p->groups[k].parent >= 0 ? -1 : -2;
    }
    for (k = 0; k < p->source_count; k++) {
        const ValueSource *src = &p->sources[k];
        ValueGroup *g = &p->groups[src->group];
        int32_t cost = guide_hold_cost(weight_at(f, src->at), opening_lost(f, src->at));

        g->cost = cost > g->cost ? cost : g->cost;
        g->temp = before_table(f, src->at) ? -1 : g->temp;
    }
    for (k = 0; k < p->group_count; k++) {
        p->groups[k].benefit = -p->groups[k].cost;
    }
    for (k = 0; k < p->use_count; k++) {
        const ValueUse *use = &p->uses[k];
        ValueGroup *g = &p->groups[use->group];
        int32_t saved;

        if (!use->live) {
            continue;
        }
        saved = guide_use_saving(code, use->start, use->end, weight_at(f, use->end),
                                 branches_between(f, label, source_before(p, use->group, use->start),
                                                  use->start));
        g->benefit = guide_add(g->benefit, saved);
        g->last = use->end > g->last ? use->end : g->last;
        if (before_table(f, use->end)) {
            g->temp = -1;
        }
    }
    for (k = 0; k < p->group_count; k++) {
        if (p->groups[k].benefit <= 0) {
            p->groups[k].temp = -1;
        }
    }
    free(label);
}

/* Drops the groups with a first copy that a held use replaces, until none is left. */
static void resolve(const StackFunction *f, ValuePlan *p)
{
    int count = f->end - f->begin;
    char *covered = malloc((size_t)count);
    int changed = 1;

    if (covered == NULL) {
        abort();
    }
    while (changed) {
        int k;

        changed = 0;
        memset(covered, 0, (size_t)count);
        for (k = 0; k < p->use_count; k++) {
            const ValueUse *use = &p->uses[k];
            int i;

            if (use->live && p->groups[use->group].temp != -1) {
                for (i = use->start; i <= use->end; i++) {
                    covered[i - f->begin] = 1;
                }
            }
        }
        for (k = 0; k < p->source_count; k++) {
            ValueGroup *g = &p->groups[p->sources[k].group];

            if (g->temp != -1 && covered[p->sources[k].at - f->begin]) {
                g->temp = -1;
                changed = 1;
            }
        }
    }
    free(covered);
}

static int overlaps(const ValuePlan *p, int temp, const ValueGroup *g)
{
    int k;

    for (k = 0; k < p->group_count; k++) {
        const ValueGroup *o = &p->groups[k];

        if (o->temp == temp && o->source <= g->last && g->source <= o->last) {
            return 1;
        }
    }
    return 0;
}

int value_plan(const StackFunction *f, ValuePlan *p, int limit)
{
    weigh(f, p);
    resolve(f, p);
    p->temps = 0;
    for (;;) {
        ValueGroup *best = NULL;
        int k;
        int t;

        for (k = 0; k < p->group_count; k++) {
            if (p->groups[k].temp == -2 && (best == NULL || p->groups[k].benefit > best->benefit)) {
                best = &p->groups[k];
            }
        }
        if (best == NULL) {
            break;
        }
        best->temp = -3; /* placing */
        for (t = 0; t < p->temps && overlaps(p, t, best); t++) {
        }
        if (t == p->temps && p->temps < limit &&
            best->benefit > guide_depth_charge(VALUE_ENTRY_DEPTH, f->peak + f->locals, p->temps + 1)) {
            p->temps++;
        }
        best->temp = t < p->temps ? t : -1;
    }
    return p->temps;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
