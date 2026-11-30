#include "ssa.h"

/* The text form of a lifted function, one line per block header, operation and exit stack:
 *
 *   function NAME
 *   block B<n> preds B<a>,B<b> succs ... idom B<d> depth <k> params v<i>,...
 *     v<n> = <MNEMONIC>[.tracked|.fresh|.device] <operands> [m<in> -> m<out>]
 *     exit v<i>,...
 *
 * An empty list or a missing dominator prints as "-". Operands are the immediate or symbol, then
 * the values, separated by ", "; a branch names its target block. */

static const char *const refusal_names[SSA_REFUSE_COUNT] = {
    "ok", "fixed", "context", "jmpi", "effect", "interrupt", "variadic", "depth"
};

const char *ssa_refusal_name(SsaRefusal r)
{
    return r >= SSA_OK && r < SSA_REFUSE_COUNT ? refusal_names[r] : "unknown";
}

static void put_int(Buffer *out, int v)
{
    char digits[12];
    unsigned int u = v < 0 ? 0u - (unsigned int)v : (unsigned int)v;
    int n = 0;

    do {
        digits[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u != 0);
    if (v < 0) {
        buf_putc(out, '-');
    }
    while (n > 0) {
        buf_putc(out, digits[--n]);
    }
}

/* Prints " " then PREFIX<n> for each of the list, separated by ",", or " -". */
static void put_list(Buffer *out, const char *prefix, const int *list, int n)
{
    int i;

    buf_putc(out, ' ');
    if (n == 0) {
        buf_putc(out, '-');
    }
    for (i = 0; i < n; i++) {
        buf_puts(out, i > 0 ? "," : "");
        buf_puts(out, prefix);
        put_int(out, list[i]);
    }
}

static void put_header(Buffer *out, const SsaFunc *f, int b)
{
    const SsaBlock *block = &f->blocks[b];

    buf_puts(out, "block B");
    put_int(out, b);
    buf_puts(out, " preds");
    put_list(out, "B", block->preds, block->npreds);
    buf_puts(out, " succs");
    put_list(out, "B", block->succs, block->nsuccs);
    buf_puts(out, " idom");
    put_list(out, "B", &block->idom, block->idom >= 0);
    buf_puts(out, " depth ");
    put_int(out, block->loop_depth);
    if (f->rpo_index[b] < 0) {
        buf_puts(out, " unreachable\n");
        return;
    }
    buf_puts(out, " params");
    put_list(out, "v", block->params, block->nparams);
    buf_putc(out, '\n');
}

static void put_mnemonic(Buffer *out, const SsaOp *op)
{
    static const char *const access[] = { "", ".tracked", ".fresh", ".device" };

    if (op->code == SSA_PARAM || op->code == SSA_UNDEF) {
        buf_puts(out, op->code == SSA_PARAM ? "PARAM" : "UNDEF");
        return;
    }
    buf_puts(out, op_mnemonic(op->code));
    if (op->access < sizeof access / sizeof access[0]) {
        buf_puts(out, access[op->access]);
    }
}

/* The immediate as signed decimal, or the symbol: a branch's block, else its name plus offset. */
static int put_immediate(Buffer *out, const SsaFunc *f, const SsaOp *op)
{
    const Image *im = f->im;

    if (op->kind == OPND_IMM && op->code != SSA_PARAM) {
        buf_putc(out, ' ');
        put_int(out, (int)op->imm);
        return 1;
    }
    if (op->kind != OPND_REF || op->ref < 0 || op->ref >= im->sym_count) {
        return 0;
    }
    if ((op->code == OP_JMP || op->code == OP_JZ) && f->sym_block[op->ref] >= 0) {
        buf_puts(out, " B");
        put_int(out, f->sym_block[op->ref]);
        return 1;
    }
    buf_putc(out, ' ');
    if (im->syms[op->ref].name != NULL) {
        buf_puts(out, im->syms[op->ref].name);
    } else {
        buf_puts(out, "__L");
        put_int(out, op->ref);
    }
    if (op->imm != 0) {
        buf_putc(out, '+');
        put_int(out, (int)op->imm);
    }
    return 1;
}

static void put_op(Buffer *out, const SsaFunc *f, int id)
{
    const SsaOp *op = &f->ops[id];
    int any;
    int i;

    buf_puts(out, "  v");
    put_int(out, id);
    buf_puts(out, " = ");
    put_mnemonic(out, op);
    any = put_immediate(out, f, op);
    for (i = 0; i < op->nargs; i++) {
        buf_puts(out, any ? ", v" : " v");
        put_int(out, op->args[i]);
        any = 1;
    }
    if (op->mem_in != 0 || op->mem_out != 0) {
        buf_puts(out, " m");
        put_int(out, op->mem_in);
        buf_puts(out, " -> m");
        put_int(out, op->mem_out);
    }
    buf_putc(out, '\n');
}

void ssa_dump(const SsaFunc *f, const char *name, Buffer *out)
{
    int b;
    int i;

    buf_puts(out, "function ");
    buf_puts(out, name);
    buf_putc(out, '\n');
    for (b = 0; b < f->nblocks; b++) {
        const SsaBlock *block = &f->blocks[b];

        put_header(out, f, b);
        if (f->rpo_index[b] < 0) {
            continue;
        }
        for (i = 0; i < block->nops; i++) {
            put_op(out, f, block->ops[i]);
        }
        buf_puts(out, "  exit");
        put_list(out, "v", block->exit_stack, block->exit_depth);
        buf_putc(out, '\n');
    }
}
