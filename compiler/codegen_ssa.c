/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "ssa_lower.h"
#include "ssa_sink.h"
#include "sys.h"

#include <stdlib.h>
#include <string.h>

/* The SSA optimiser's entry from code generation (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md). It lifts the frame-based code of each function, before the stack-locals pass, and
 * prints the result for --ssa-dump and --ssa-report. The function's peephole pass runs first
 * (peephole_lift, which keeps symbol addends apart), since its compare and branch folds need the
 * frame code's LDL operands; a function that then stays on the old path starts again from its code
 * as generated. The step 3 passes run on every function the lifter accepts. On the SSA path (--ssa)
 * step 4 allocates its values (ssa_alloc.c) and lowers it again (ssa_lower.c), which places the
 * stack slots itself, so the stack-locals pass does not run on the result. A function step 4 does
 * not allocate or cannot lower stays on the old path, the normal --no-ssa lowering. With
 * --ssa-naive or --no-stack-locals every function takes step 2's lowering (ssa_lower_naive.c) and
 * the stack-locals pass instead. */

/* The frame offsets of the function's word locals, which may become SSA variables. A record
 * result's pointer (ret_slot) is not a local, so it stays memory. */
static void collect_slots(Gen *g, SsaFunc *f)
{
    const Obj *local;
    int32_t *slots;
    int n = 0;

    for (local = g->fn->locals; local != NULL; local = local->next) {
        n++;
    }
    slots = arena_alloc(&f->arena, sizeof *slots * (size_t)(n + g->inline_count + 1));
    n = 0;
    for (local = g->fn->locals; local != NULL; local = local->next) {
        if (gen_is_word_local(local)) {
            slots[n++] = gen_slot(g, local);
        }
    }
    if (g->inline_count > 0) {
        memcpy(slots + n, g->inline_slots, sizeof *slots * (size_t)g->inline_count);
        n += g->inline_count;
    }
    f->slots = slots;
    f->nslots = n;
}

static SsaRefusal lift(Gen *g, SsaFunc *f, int enter)
{
    const Obj *fn = g->fn;

    if (!ssa_cfg_build(f, g->im, enter, g->im->count)) {
        return f->bad_branch ? SSA_REFUSE_BRANCH : SSA_REFUSE_JMPI;
    }
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = gen_arg_words(fn);
    f->result_words = fn->type->base->kind == TY_VOID ? 0 : 1;
    f->is_interrupt = fn->is_interrupt;
    f->keep_frame = g->keep_frames;
    f->is_variadic = fn->type->is_variadic;
    f->self = gen_obj_ref(g, g->fn);
    collect_slots(g, f);
    return ssa_lift(f);
}

/* The --ssa-dump text of f before the passes, or its refusal. */
static void dump_lifted(Gen *g, SsaFunc *f, SsaRefusal r, const char *name, Buffer *out)
{
    if (!(g->ssa & CODEGEN_SSA_DUMP)) {
        return;
    }
    if (r == SSA_OK) {
        ssa_dump(f, name, out);
        return;
    }
    buf_puts(out, "function ");
    buf_puts(out, name);
    buf_puts(out, " refused ");
    buf_puts(out, ssa_refusal_name(r));
    buf_putc(out, '\n');
}

/* Step 3: SCCP, GVN, LICM, then DCE, repeated once. With --ssa-dump, prints f after them as
 * NAME.opt. */
static void optimise(Gen *g, SsaFunc *f, const char *name, Buffer *out)
{
    Buffer opt;
    int round;

    for (round = 0; round < 2; round++) {
        ssa_sccp(f);
        ssa_gvn(f);
        ssa_licm(f);
        ssa_dce(f);
    }
    if (g->ssa & CODEGEN_SSA_DUMP) {
        buf_init(&opt);
        buf_puts(&opt, name);
        buf_puts(&opt, ".opt");
        ssa_dump(f, opt.data, out);
        buf_free(&opt);
    }
}

/* Removes the prologue marker of gen_function, which no jump reaches, from the lowered code. */
static void drop_marker(Gen *g, int enter, int marker)
{
    Image *im = g->im;
    int i;

    for (i = enter; i < im->count && marker >= 0; i++) {
        if (im->code[i].op == OP_LABEL && im->code[i].ref == marker) {
            memmove(im->code + i, im->code + i + 1, sizeof *im->code * (size_t)(im->count - i - 1));
            im->count--;
            return;
        }
    }
}

/* Step 4: returns what it did (SsaStep4); every outcome but SSA_STEP4_LOWERED leaves f on the old
 * path. A lowered function's symbol records its stack need, for the call charges of the functions
 * after it (ssa_alloc_calls.c). */
static SsaStep4 lower(Gen *g, SsaFunc *f, int enter, int marker)
{
    int lowered;

    ssa_cost_mark_addresses(f);
    ssa_sink(f);
    if (!ssa_live_compute(f) || ssa_alloc(f) < 0) {
        return SSA_STEP4_ALLOC;
    }
    lowered = ssa_lower(f, g->im);
    if (lowered < 0) {
        return (SsaStep4)-lowered;
    }
    g->im->syms[gen_obj_ref(g, g->fn)].stack_need = f->alloc->need;
    drop_marker(g, enter, marker);
    return SSA_STEP4_LOWERED;
}

/* The guard compares repeated frame traffic. Acyclic functions need no second emission
 * or private symbol table. Keep irreducible regions eligible for the post-lowering check. */
static int guard_has_loop(const SsaFunc *f)
{
    int k;

    for (k = 0; k < f->nrpo; k++) {
        const SsaBlock *block = &f->blocks[f->rpo[k]];

        if (block->loop_depth || block->irreducible) {
            return 1;
        }
    }
    return 0;
}

/* Step 4, or step 2's lowering with --ssa-naive or --no-stack-locals: returns 1 when f was lowered
 * by step 4, 0 when it is to take step 2's, and -1 when it stays on the old path. Reports step 4's
 * outcome with --ssa-report. */
static int lower_reported(Gen *g, SsaFunc *f, const char *name, int enter, int marker,
                          const Insn *raw, int count)
{
    Image normal;
    SsaStep4 outcome;
    Buffer out;

    if ((g->ssa & CODEGEN_SSA_NAIVE) || !g->stack_locals) {
        return 0;
    }
    image_init(&normal);
    if (!(g->ssa & CODEGEN_SSA_NO_GUARD) && guard_has_loop(f)) {
        gen_guard_normal(g, &normal, raw, count, marker);
    }
    outcome = lower(g, f, enter, marker);
    if (outcome == SSA_STEP4_LOWERED && normal.code != NULL && gen_guard_choose(g, &normal, enter)) {
        outcome = SSA_STEP4_NORMAL;
    }
    image_free(&normal);
    if (g->ssa & CODEGEN_SSA_REPORT) {
        buf_init(&out);
        ssa_report_step4(&g->ssa_report, name, outcome, &out);
        if (out.len > 0) {
            sys_diag(out.data);
        }
        buf_free(&out);
    }
    return outcome == SSA_STEP4_LOWERED || outcome == SSA_STEP4_NORMAL ? 1 : -1;
}

/* Keeps the function's code from index enter, sets *n to its length, and runs the function's
 * peephole pass for the lift (peephole_lift), with or without --ssa, so that --ssa-dump and
 * --ssa-report show what the SSA path lifts. Returns the kept code, or NULL when the function
 * cannot take step 4 and the pass does not run. */
static Insn *peephole_first(Gen *g, int enter, int *n)
{
    Insn *kept;

    *n = g->im->count - enter;
    if (!g->stack_locals || g->loop_stack != NULL) {
        return NULL;
    }
    kept = malloc(sizeof *kept * (size_t)(*n > 0 ? *n : 1));
    if (kept == NULL) {
        abort();
    }
    memcpy(kept, g->im->code + enter, sizeof *kept * (size_t)*n);
    gen_peephole_function(g, enter, 1);
    return kept;
}

/* Puts back the code kept by peephole_first, for the old path, which runs its own peephole pass,
 * and returns 0. */
static int old_path(Gen *g, int enter, Insn *kept, int n)
{
    if (kept != NULL) {
        gen_set_tail(g, enter, kept, n);
    }
    free(kept);
    return 0;
}

int gen_ssa_function(Gen *g, int enter, int marker)
{
    const char *name = g->fn->name != NULL ? g->fn->name : "?";
    SsaFunc f;
    SsaRefusal r;
    Buffer out;
    Insn *kept;
    int nkept;
    int slots = -1;
    int step4 = 0;

    if (g->ssa == 0) {
        return 0;
    }
    kept = peephole_first(g, enter, &nkept);
    buf_init(&out);
    r = lift(g, &f, enter);
    dump_lifted(g, &f, r, name, &out);
    if (r == SSA_OK) {
        optimise(g, &f, name, &out);
    }
    if (g->ssa & CODEGEN_SSA_REPORT) {
        ssa_report_function(&g->ssa_report, name, r, &f, &out);
    }
    if (out.len > 0) {
        sys_diag(out.data);
    }
    buf_free(&out);
    if ((g->ssa & CODEGEN_SSA) && r == SSA_OK && g->loop_stack == NULL) {
        step4 = lower_reported(g, &f, name, enter, marker, kept, nkept);
        if (step4 == 0) {
            slots = ssa_lower_naive(&f, g->im);
        }
    }
    ssa_func_free(&f);
    if (step4 < 0 || (step4 == 0 && slots < 0)) {
        return old_path(g, enter, kept, nkept);
    }
    free(kept);
    if (step4 > 0) {
        return 1;
    }
    g->ssa_frame = g->frame;
    g->ssa_slots = slots;
    g->frame += 4u * (uint32_t)slots;
    if (!gen_stack_locals(g, enter, marker) && g->frameless_leaves) {
        gen_omit_leaf_frame(g, enter);
    }
    g->ssa_slots = 0;
    return 1;
}

void gen_ssa_report(Gen *g)
{
    Buffer out;

    if (!(g->ssa & CODEGEN_SSA_REPORT)) {
        return;
    }
    buf_init(&out);
    ssa_report_total(&g->ssa_report, &out);
    sys_diag(out.data);
    buf_free(&out);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
