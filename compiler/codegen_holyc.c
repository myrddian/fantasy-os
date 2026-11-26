#include "gen.h"

/* Code for the HolyC32 additions (spec/lang/holyc32-v1.md): native-op intrinsics, asm blocks
 * and the routine that runs every file's top-level statements. */

/* Fix, Unfix, Tag, Cons, Car, Cdr and SetInterruptHandler: the operands, then the opcode. */
void gen_native(Gen *g, Node *n)
{
    gen_expr(g, n->lhs);
    if (n->rhs != NULL) {
        gen_expr(g, n->rhs);
    }
    gen_op(g, (Op)n->value);
}

/* The block's instructions as written, each pinned against the peephole pass. */
void gen_asm(Gen *g, Node *n)
{
    const AsmInsn *a;

    for (a = n->asm_insns; a != NULL; a = a->next) {
        int i;

        if (a->ref != NULL) {
            i = emit_ref(g->im, (Op)a->op, gen_obj_ref(g, a->ref), 0);
        } else if (a->has_operand) {
            i = emit_imm(g->im, (Op)a->op, a->imm);
        } else {
            i = emit_op(g->im, (Op)a->op);
        }
        g->im->code[i].fixed = 1;
    }
}

/* __cc_toplevel: each unit's top-level routine, in the order the files were given. */
void gen_toplevel_hook(Gen *g)
{
    int i;

    for (i = 0; i < g->prog->unit_count; i++) {
        if (g->prog->units[i].toplevel != NULL) {
            gen_jump(g, OP_CALL, gen_obj_ref(g, g->prog->units[i].toplevel));
        }
    }
    gen_op(g, OP_RET);
}
