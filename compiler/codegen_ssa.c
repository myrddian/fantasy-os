#include "gen.h"

#include "ssa_lower.h"
#include "sys.h"

#include <string.h>

/* The SSA optimiser's entry from code generation (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md). It lifts the frame-based code of each function, before the stack-locals pass, and
 * prints the result for --ssa-dump and --ssa-report. The step 3 passes run on every function the
 * lifter accepts. On the SSA path (--ssa) step 4 allocates its values (ssa_alloc.c) and lowers it
 * again (ssa_lower.c), which places the stack slots itself, so the stack-locals pass does not run
 * on the result. A function step 4 does not allocate takes step 2's lowering (ssa_lower_naive.c)
 * and the stack-locals pass instead, as every function does with --ssa-naive or --no-stack-locals;
 * one it allocates but cannot lower stays on the old path. */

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
    slots = arena_alloc(&f->arena, sizeof *slots * (size_t)(n > 0 ? n : 1));
    n = 0;
    for (local = g->fn->locals; local != NULL; local = local->next) {
        if (gen_is_word_local(local)) {
            slots[n++] = gen_slot(g, local);
        }
    }
    f->slots = slots;
    f->nslots = n;
}

static SsaRefusal lift(Gen *g, SsaFunc *f, int enter)
{
    const Obj *fn = g->fn;

    if (!ssa_cfg_build(f, g->im, enter, g->im->count)) {
        return SSA_REFUSE_JMPI;
    }
    ssa_dom_compute(f);
    ssa_loops_find(f);
    f->arg_words = gen_arg_words(fn);
    f->result_words = fn->type->base->kind == TY_VOID ? 0 : 1;
    f->is_interrupt = fn->is_interrupt;
    f->is_variadic = fn->type->is_variadic;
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

/* Step 4: returns what it did (SsaStep4). SSA_STEP4_NAIVE leaves f to step 2's lowering, and the
 * refusals of ssa_lower leave it on the old path. A lowered function's symbol records its stack
 * need, for the call charges of the functions after it (ssa_alloc_calls.c). */
static SsaStep4 lower(Gen *g, SsaFunc *f, int enter, int marker)
{
    int lowered;

    ssa_live_compute(f);
    if (ssa_alloc(f) < 0) {
        return SSA_STEP4_NAIVE;
    }
    lowered = ssa_lower(f, g->im);
    if (lowered < 0) {
        return (SsaStep4)-lowered;
    }
    g->im->syms[gen_obj_ref(g, g->fn)].stack_need = f->alloc->need;
    drop_marker(g, enter, marker);
    return SSA_STEP4_LOWERED;
}

/* Step 4, or step 2's lowering where step 4 does not apply: returns 1 when f was lowered by step
 * 4, 0 when it took step 2's, and -1 when it stays on the old path. Reports the outcome with
 * --ssa-report. */
static int lower_reported(Gen *g, SsaFunc *f, const char *name, int enter, int marker)
{
    SsaStep4 outcome;
    Buffer out;

    if ((g->ssa & CODEGEN_SSA_NAIVE) || !g->stack_locals) {
        return 0;
    }
    outcome = lower(g, f, enter, marker);
    if (g->ssa & CODEGEN_SSA_REPORT) {
        buf_init(&out);
        ssa_report_step4(&g->ssa_report, name, outcome, &out);
        if (out.len > 0) {
            sys_diag(out.data);
        }
        buf_free(&out);
    }
    return outcome == SSA_STEP4_LOWERED ? 1 : outcome == SSA_STEP4_NAIVE ? 0 : -1;
}

int gen_ssa_function(Gen *g, int enter, int marker)
{
    const char *name = g->fn->name != NULL ? g->fn->name : "?";
    SsaFunc f;
    SsaRefusal r;
    Buffer out;
    int slots = -1;
    int step4 = 0;

    if (g->ssa == 0) {
        return 0;
    }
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
        step4 = lower_reported(g, &f, name, enter, marker);
        if (step4 == 0) {
            slots = ssa_lower_naive(&f, g->im);
        }
    }
    ssa_func_free(&f);
    if (step4 != 0) {
        return step4 > 0;
    }
    if (slots < 0) {
        return 0;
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
