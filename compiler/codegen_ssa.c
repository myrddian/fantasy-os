#include "gen.h"

#include "ssa.h"
#include "sys.h"

/* The SSA optimiser's entry from code generation (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md). For now it only lifts the frame-based code of each function, before the
 * stack-locals pass, and prints the result for --ssa-dump and --ssa-report. */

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

void gen_ssa_inspect(Gen *g, int enter)
{
    const char *name = g->fn->name != NULL ? g->fn->name : "?";
    SsaFunc f;
    SsaRefusal r = lift(g, &f, enter);
    Buffer out;

    buf_init(&out);
    if ((g->ssa & CODEGEN_SSA_DUMP) && r == SSA_OK) {
        ssa_dump(&f, name, &out);
    } else if (g->ssa & CODEGEN_SSA_DUMP) {
        buf_puts(&out, "function ");
        buf_puts(&out, name);
        buf_puts(&out, " refused ");
        buf_puts(&out, ssa_refusal_name(r));
        buf_putc(&out, '\n');
    }
    if (g->ssa & CODEGEN_SSA_REPORT) {
        ssa_report_function(&g->ssa_report, name, r, arena_used(&f.arena), &out);
    }
    if (out.len > 0) {
        sys_diag(out.data);
    }
    buf_free(&out);
    ssa_func_free(&f);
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
