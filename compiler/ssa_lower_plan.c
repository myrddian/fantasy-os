#include "ssa_lower.h"

#include <string.h>

/* Where the values of step 2's lowering live (ssa_lower_naive.c): their uses, which of them stay
 * on the stack, and the room the new code needs. */

int ssa_lower_is_var_param(const SsaOp *op)
{
    return op->code == SSA_PARAM || (op->code == SSA_PHI && op->imm != SSA_MEMORY_VAR);
}

/* A constant, which is written again at each use instead of being kept. */
int ssa_lower_is_constant(const SsaOp *op)
{
    return op->code == OP_LIT && op->nargs == 0;
}

/* A value defined by an instruction, rather than a parameter, SSA_UNDEF or SSA_MEMORY. */
int ssa_lower_is_insn_value(const SsaOp *op)
{
    return op->code < SSA_PARAM && op->nres == 1;
}

static int pred_index(const SsaFunc *f, int s, int b)
{
    int i;

    for (i = 0; i < f->blocks[s].npreds && f->blocks[s].preds[i] != b; i++) {
    }
    return i;
}

/* The value that block b passes to parameter p of its successor s. */
int ssa_lower_passed(const SsaFunc *f, int b, int s, int p)
{
    const SsaOp *op = &f->ops[p];

    if (op->code == SSA_PARAM) {
        return f->blocks[b].exit_stack[op->imm];
    }
    return op->args[pred_index(f, s, b)];
}

static void count_use(SsaLower *lo, int v, int b, int cross)
{
    if (v < 0 || v == lo->f->undef) {
        return;
    }
    lo->uses[v]++;
    if (cross || lo->f->ops[v].block != b) {
        lo->cross[v] = 1;
    }
}

void ssa_lower_count_uses(SsaLower *lo)
{
    SsaFunc *f = lo->f;
    int k;
    int i;
    int j;

    for (k = 0; k < f->nrpo; k++) {
        int b = f->rpo[k];
        const SsaBlock *block = &f->blocks[b];

        for (i = 0; i < block->nops; i++) {
            const SsaOp *op = &f->ops[block->ops[i]];

            for (j = 0; j < op->nargs; j++) {
                count_use(lo, op->args[j], b, 0);
            }
        }
        for (i = 0; i < block->nsuccs; i++) {
            const SsaBlock *succ = &f->blocks[block->succs[i]];

            for (j = 0; j < succ->nparams; j++) {
                if (ssa_lower_is_var_param(&f->ops[succ->params[j]])) {
                    count_use(lo, ssa_lower_passed(f, b, block->succs[i], succ->params[j]), b, 1);
                }
            }
        }
    }
    for (i = 0; i < f->nops; i++) {
        lo->left[i] = lo->uses[i];
        lo->temp[i] = (char)(ssa_lower_is_insn_value(&f->ops[i]) && !ssa_lower_is_constant(&f->ops[i]) &&
                             lo->uses[i] == 1 && !lo->cross[i]);
    }
}

/* The k leading operands of op that are the top k words of stack[0, depth) in order. */
static int matched(const char *temp, const int *stack, const SsaOp *op, int depth)
{
    int k;
    int i;

    for (k = op->nargs < depth ? op->nargs : depth; k > 0; k--) {
        for (i = 0; i < k && temp[op->args[i]] && stack[depth - k + i] == op->args[i]; i++) {
        }
        if (i == k) {
            return k;
        }
    }
    return 0;
}

int ssa_lower_reversible(const SsaOp *op)
{
    return op->code < SSA_PARAM && op->code != OP_RET && op->nargs == 2;
}

/* 1 when op, with no leading temporary in place, may take its second operand, a temporary on top,
 * in place and its first pushed after it. */
static int reversed(const char *temp, const int *stack, const SsaOp *op, int depth)
{
    return ssa_lower_reversible(op) && depth > 0 && op->args[1] >= 0 && temp[op->args[1]] &&
           stack[depth - 1] == op->args[1];
}

/* Simulates the temporaries of block b: an operand that is not on top in order when its one use
 * comes goes to a slot instead. With reverse, an operation may also take its second operand in
 * place before its first (ssa_lower_reversible). Each one leaves the simulated stack by its
 * block's end. */
void ssa_lower_settle_temps(const SsaFunc *f, char *temp, int *stack, int b, int reverse)
{
    const SsaBlock *block = &f->blocks[b];
    int depth = 0;
    int i;
    int a;

    for (i = 0; i < block->nops; i++) {
        const SsaOp *op = &f->ops[block->ops[i]];
        int k = matched(temp, stack, op, depth);
        int r = reverse && k == 0 && reversed(temp, stack, op, depth);
        int s;

        for (a = k; a < op->nargs; a++) {
            if (!temp[op->args[a]] || (r && a == 1)) {
                continue;
            }
            temp[op->args[a]] = 0;
            for (s = 0; s < depth && stack[s] != op->args[a]; s++) {
            }
            if (s == depth) {
                continue;
            }
            memmove(stack + s, stack + s + 1, sizeof *stack * (size_t)(depth - s - 1));
            depth--;
        }
        depth -= k + r;
        if (temp[op->id]) {
            stack[depth++] = op->id;
        }
    }
}

int ssa_lower_last_passed(SsaLower *lo, int b)
{
    const SsaFunc *f = lo->f;
    const SsaBlock *block = &f->blocks[b];
    int last = -1;
    int i;
    int j;

    for (i = 0; i < block->nsuccs; i++) {
        const SsaBlock *succ = &f->blocks[block->succs[i]];

        for (j = 0; j < succ->nparams; j++) {
            int p = succ->params[j];

            if (ssa_lower_is_var_param(&f->ops[p])) {
                int v = ssa_lower_passed(f, b, block->succs[i], p);

                lo->mark[v >= 0 ? v : f->nops] = b + 1;
            }
        }
    }
    for (i = 0; i < block->nops; i++) {
        last = lo->mark[block->ops[i]] == b + 1 ? i : last;
    }
    return last;
}

/* Enough entries for the new code: each operation with its loads and its store or drop, the
 * parameters' stores and copies, the arguments' stores, and every original entry. */
static int room(const SsaFunc *f)
{
    int n = f->arg_words + 1;
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        n += block->end - block->first + 2 * block->nparams + (block->label >= 0);
        for (i = 0; i < block->nops; i++) {
            n += f->ops[block->ops[i]].nargs + 2;
        }
        for (i = 0; i < block->nsuccs; i++) {
            n += 2 * f->blocks[block->succs[i]].nparams;
        }
    }
    return n;
}

void ssa_lower_setup(SsaLower *lo, SsaFunc *f)
{
    size_t n = (size_t)f->nops + 1;
    int i;

    memset(lo, 0, sizeof *lo);
    lo->f = f;
    lo->uses = arena_alloc(&f->arena, sizeof *lo->uses * n);
    lo->left = arena_alloc(&f->arena, sizeof *lo->left * n);
    lo->cross = arena_alloc(&f->arena, n);
    lo->temp = arena_alloc(&f->arena, n);
    lo->slot = arena_alloc(&f->arena, sizeof *lo->slot * n);
    lo->pslot = arena_alloc(&f->arena, sizeof *lo->pslot * n);
    lo->mark = arena_alloc(&f->arena, sizeof *lo->mark * n);
    lo->pool = arena_alloc(&f->arena, sizeof *lo->pool * n);
    lo->stack = arena_alloc(&f->arena, sizeof *lo->stack * n);
    lo->out = arena_alloc(&f->arena, sizeof *lo->out * (size_t)room(f));
    lo->frame = f->im->code[f->begin].imm;
    lo->enter = -1;
    for (i = 0; i < f->nops; i++) {
        lo->slot[i] = -1;
        lo->pslot[i] = -1;
    }
}

/* A label a pass made for a block: it has a block but no place in the image. */
static int is_new_label(const SsaFunc *f, int ref)
{
    return ref >= 0 && ref < f->nsyms && f->sym_block[ref] >= 0 && f->sym_pos[ref] < 0;
}

void ssa_lower_bind_labels(SsaFunc *f, Image *im)
{
    int *real = arena_alloc(&f->arena, sizeof *real * (size_t)(f->nsyms + 1));
    int b;
    int i;

    for (b = 0; b < f->nblocks; b++) {
        if (f->blocks[b].label >= 0) {
            real[f->blocks[b].label] = image_new_id(im);
            f->blocks[b].label = real[f->blocks[b].label];
        }
    }
    for (b = 0; b < f->nblocks; b++) {
        for (i = 0; i < f->blocks[b].nops; i++) {
            SsaOp *op = &f->ops[f->blocks[b].ops[i]];

            if ((op->code == OP_JMP || op->code == OP_JZ) && op->kind == OPND_REF &&
                is_new_label(f, op->ref)) {
                op->ref = real[op->ref];
            }
        }
    }
}
