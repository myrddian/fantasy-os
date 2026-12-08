/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "value_model.h"
#include "stack_locals.h"

#include <stdlib.h>
#include <string.h>

/* Runs the stack-locals pass (stack_locals.h) over the function just generated, which is the
 * tail of the image from its ENTER at index enter. Interrupt handlers and variadic functions
 * keep their frames, as does any function the pass cannot prove. */

void gen_set_effect(Gen *g, int index, int pop, int push)
{
    Insn *in = &g->im->code[index];

    in->effect = 1;
    in->pop = (uint16_t)pop;
    in->push = (uint8_t)push;
}

int gen_arg_words(const Obj *fn)
{
    const Obj *p;
    int words = type_is_record(fn->type->base) ? 1 : 0;

    for (p = fn->params; p != NULL; p = p->next_param) {
        words += type_is_record(p->type) ? (p->type->size + 3) / 4 : 1;
    }
    return words;
}

int gen_is_word_local(const Obj *local)
{
    return local->type->size == 4 && !local->type->is_volatile &&
           !type_has_volatile_storage(local->type);
}

/* The word slots: the word locals, a record result's pointer and the SSA lowering's slots. */
static int collect_slots(Gen *g, StackSlot *slots)
{
    const Obj *local;
    int count = 0;
    int s;

    for (local = g->fn->locals; local != NULL; local = local->next) {
        if (gen_is_word_local(local)) {
            slots[count++].offset = gen_slot(g, local);
        }
    }
    if (type_is_record(g->fn->type->base)) {
        slots[count++].offset = g->ret_slot;
    }
    for (s = 0; s < g->inline_count; s++) {
        slots[count++].offset = g->inline_slots[s];
    }
    for (s = 0; s < g->ssa_slots; s++) {
        slots[count++].offset = -(int32_t)(g->ssa_frame + 4u * (uint32_t)(s + 1));
    }
    return count;
}

static int count_locals(const Obj *fn)
{
    const Obj *local;
    int count = 1;

    for (local = fn->locals; local != NULL; local = local->next) {
        count++;
    }
    return count;
}

/* Sets or clears the position of each label of the function. */
static void mark_labels(Gen *g, const StackFunction *f, int set)
{
    const Image *im = g->im;
    int i;

    if (set) {
        int old = g->stack_label_cap;

        g->stack_labels = gen_grow(g->stack_labels, &g->stack_label_cap, im->sym_count,
                                   sizeof *g->stack_labels);
        for (i = old; i < g->stack_label_cap; i++) {
            g->stack_labels[i] = -1;
        }
    }
    for (i = f->begin; i < f->end; i++) {
        if (im->code[i].op == OP_LABEL && im->code[i].ref >= 0 && im->code[i].ref < im->sym_count) {
            g->stack_labels[im->code[i].ref] = set ? i : -1;
        }
    }
}

void gen_set_tail(Gen *g, int begin, const Insn *code, int n)
{
    g->im->code = gen_grow(g->im->code, &g->im->cap, begin + n, sizeof *g->im->code);
    memcpy(g->im->code + begin, code, (size_t)n * sizeof *code);
    g->im->count = begin + n;
}

static void replace_tail(Gen *g, const StackFunction *f)
{
    Insn *out = malloc((size_t)stack_locals_room(f) * sizeof *out);

    if (out == NULL) {
        abort();
    }
    gen_set_tail(g, f->begin, out, stack_locals_rewrite(f, out));
    free(out);
}

void gen_peephole_function(Gen *g, int enter, int lift)
{
    Image slice = *g->im;

    slice.code = g->im->code + enter;
    slice.count = g->im->count - enter;
    if (lift) {
        peephole_lift(&slice);
    } else {
        peephole(&slice, NULL);
    }
    g->im->count = enter + slice.count;
}

/* The function's own peephole pass, with the prologue marker still in place, then the marker
 * is removed so that the image's final pass may join the prologue's last STL to the body. */
static void peephole_function(Gen *g, int enter, int marker)
{
    int i;

    gen_peephole_function(g, enter, 0);
    for (i = enter; i < g->im->count; i++) {
        if (g->im->code[i].op == OP_LABEL && g->im->code[i].ref == marker) {
            memmove(g->im->code + i, g->im->code + i + 1,
                    (size_t)(g->im->count - i - 1) * sizeof *g->im->code);
            g->im->count--;
            return;
        }
    }
}

int gen_stack_analyse(Gen *g, StackFunction *f)
{
    const char *failure;

    free(f->depth);
    free(f->loop);
    f->depth = NULL;
    f->loop = NULL;
    f->peak = 0;
    f->end = g->im->count;
    mark_labels(g, f, 1);
    f->labels = g->stack_labels;
    failure = stack_locals_flow(f);
    mark_labels(g, f, 0);
    return failure != NULL ? -1 : stack_locals_choose(f);
}

static void setup(Gen *g, StackFunction *f, int enter)
{
    const Obj *fn = g->fn;

    memset(f, 0, sizeof *f);
    f->image = g->im;
    f->keep_frame = g->keep_frames;
    f->begin = enter;
    f->end = g->im->count;
    f->arg_words = gen_arg_words(fn);
    f->result_words = fn->type->base->kind == TY_VOID ? 0 : 1;
    f->slots = malloc((size_t)(count_locals(fn) + g->inline_count + g->ssa_slots + VALUE_TEMPS_MAX) * sizeof *f->slots);
    if (f->slots == NULL) {
        abort();
    }
    f->slot_count = collect_slots(g, f->slots);
}

/* Returns 1 when the function was rewritten. */
int gen_stack_locals(Gen *g, int enter, int marker)
{
    const Obj *fn = g->fn;
    StackFunction f;
    int chosen;

    if (!g->stack_locals) {
        return 0;
    }
    peephole_function(g, enter, marker);
    if (fn->is_interrupt || fn->type->is_variadic) {
        return 0;
    }
    setup(g, &f, enter);
    chosen = gen_stack_analyse(g, &f);
    if (chosen >= 0 && g->value_reuse) {
        chosen = gen_value_reuse(g, &f, chosen);
    }
    if (chosen > 0) {
        stack_locals_open(&f);
        f.cleanup = -1;
        if (stack_locals_returns(&f, &f.last_return) > 1 && f.locals >= STACK_LOCALS_SHARED_CLEANUP) {
            f.cleanup = gen_new_label(g);
            g->im->syms[f.cleanup].in_image = 1;
        }
        replace_tail(g, &f);
    }
    free(f.depth);
    free(f.loop);
    free(f.slots);
    return chosen > 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
