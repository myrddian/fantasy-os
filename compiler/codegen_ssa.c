#include "gen.h"

#include "ssa.h"
#include "sys.h"

/* The SSA optimiser's entry from code generation (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md). For now it only lifts the frame-based code of each function, before the
 * stack-locals pass, and prints the result for --ssa-dump. */

void gen_ssa_dump(Gen *g, int enter)
{
    const Obj *fn = g->fn;
    const char *name = fn->name != NULL ? fn->name : "?";
    SsaFunc f;
    SsaRefusal r;
    Buffer out;

    ssa_cfg_build(&f, g->im, enter, g->im->count);
    ssa_dom_compute(&f);
    ssa_loops_find(&f);
    f.arg_words = gen_arg_words(fn);
    f.result_words = fn->type->base->kind == TY_VOID ? 0 : 1;
    f.is_interrupt = fn->is_interrupt;
    f.is_variadic = fn->type->is_variadic;
    r = ssa_lift(&f);
    buf_init(&out);
    if (r == SSA_OK) {
        ssa_dump(&f, name, &out);
    } else {
        buf_puts(&out, "function ");
        buf_puts(&out, name);
        buf_puts(&out, " refused ");
        buf_puts(&out, ssa_refusal_name(r));
        buf_putc(&out, '\n');
    }
    sys_diag(out.data);
    buf_free(&out);
    ssa_func_free(&f);
}
