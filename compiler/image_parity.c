#include "image_parity.h"

#include "native_pack.h"
#include "stack_locals.h"

#include <stdlib.h>
#include <string.h>

/*
 * A LIT.long is 6 bytes. At an even half-word it ends inside its second word and the fetch is
 * already reading the word after; at an odd one it ends on a word boundary and the next
 * instruction waits for a whole fetch. `make bench-xch` (tools/xchbench/op.odin) measures 2
 * clocks even and 3 odd after LDL and STL, which leave the fetch time to fill its queue, and 4 at
 * either half-word in a run of short operations, where the fetch alone sets the pace.
 * A loop head's pad moves the half-word of what follows it too; it goes where no path runs it.
 */

/* How far back a loop head's pad may move, and the most instructions a literal moves past. */
#define PAD_REACH 64
#define SEGMENT_REACH 32

static int ends_flow(Op op)
{
    return op == OP_JMP || op == OP_JMPI || op == OP_RET || op == OP_IRET || op == OP_HALT;
}

/* Where the pad of the aligned label run that starts at run goes: just after the nearest earlier
 * JMP, JMPI, RET, IRET or HALT, where no path runs it, or before the run when there is none near.
 * Sets *between to the instructions between the pad and the run, whose parity sizes the pad. */
static int pad_site(const Image *im, int run, int *between)
{
    int k = 0;
    int i;

    *between = 0;
    for (i = run - 1; i >= 0 && k <= PAD_REACH; i--) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LABEL) {
            if (im->syms[in->ref].align) {
                return run;
            }
            continue;
        }
        if (in->op == OP_WORD || in->fixed || in->pad) {
            return run;
        }
        if (ends_flow(in->op)) {
            *between = k;
            return i + 1;
        }
        k++;
    }
    return run;
}

/* 1 when the run of labels that starts at i holds an aligned label. */
static int aligned_run(const Image *im, int i)
{
    if (i > 0 && im->code[i - 1].op == OP_LABEL) {
        return 0;
    }
    for (; i < im->count && im->code[i].op == OP_LABEL; i++) {
        if (im->syms[im->code[i].ref].align) {
            return 1;
        }
    }
    return 0;
}

int image_pad_sites(const Image *im, char *site)
{
    int pads = 0;
    int i;

    memset(site, 0, (size_t)im->count + 1);
    for (i = 0; i < im->count; i++) {
        if (im->code[i].op == OP_LABEL && aligned_run(im, i)) {
            int between = 0;
            int at = pad_site(im, i, &between);

            site[at] = (char)(1 + (between & 1));
            pads++;
        }
    }
    return pads;
}

/* 1 when in is encoded in 6 bytes whatever its address: not a branch, which may relax. */
static int is_long(const Insn *in)
{
    uint8_t extension;

    if (in->op == OP_LABEL || in->op == OP_WORD || in->kind == OPND_NONE || packed_control(in->op) ||
        in->form == NATIVE_SHORT) {
        return 0;
    }
    return in->form != NATIVE_AUTO || in->kind != OPND_IMM || !packed_short(in->op, in->imm, 0, &extension);
}

/* The half-word of each entry: 1 at the odd half-word of a word. Labels take the next entry's. */
static void parities(const Image *im, int object, char *par)
{
    int p = 0;
    int i;

    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];

        par[i] = (char)p;
        if (in->op == OP_LABEL) {
            continue;
        }
        if (in->op == OP_WORD) {
            p = object ? p : 0;
        } else if (in->op == OP_NOP && in->pad) {
            p ^= (p + (int)in->imm) & 1;
        } else {
            p ^= 1;
        }
    }
}

/* The words in takes and gives, as an operation on the top of the stack, and the depth it reads or
 * writes below that (TOS is depth 0), or -1. Returns 0 for what a literal may not move past:
 * control, calls, labels, pads, written asm and anything with a frame or context effect. */
static int segment_effect(const Insn *in, int *pop, int *push, int *depth)
{
    *depth = -1;
    if (in->fixed || in->pad || in->effect) {
        return 0;
    }
    switch (in->op) {
    case OP_DUP: *pop = 0; *push = 1; *depth = 0; return 1;
    case OP_OVER: *pop = 0; *push = 1; *depth = 1; return 1;
    case OP_PICK:
    case OP_PUT:
    case OP_XCH:
        if (in->kind != OPND_IMM || in->imm > STACK_LOCALS_NEAR) {
            return 0;
        }
        *depth = (int)in->imm;
        *pop = in->op == OP_PICK ? 0 : 1;
        *push = in->op == OP_PUT ? 0 : 1;
        return 1;
    case OP_LABEL:
    case OP_WORD:
    case OP_ENTER:
    case OP_LEAVE:
    case OP_NOP:
    case OP_EI:
    case OP_DI:
    case OP_WAITIRQ:
    case OP_RDCTX:
    case OP_WRCTX: return 0;
    default: return stack_locals_effect(in, pop, push) == FLOW_NEXT;
    }
}

/* The first entry of the instructions before i that make exactly one word from none below, or -1. */
static int segment_start(const Image *im, int i)
{
    int need = 1;
    int k;

    for (k = i - 1; k >= 0 && i - k <= SEGMENT_REACH; k--) {
        int pop;
        int push;
        int depth;

        if (!segment_effect(&im->code[k], &pop, &push, &depth)) {
            return -1;
        }
        need -= push;
        if (need < 0) {
            return -1;
        }
        need += pop;
        if (need == 0) {
            return k;
        }
    }
    return -1;
}

/* Makes in, which reads or writes at some depth, reach depth instead: DUP becomes OVER, and OVER
 * becomes PICK 2. */
static void reach_deeper(Insn *in, int depth)
{
    if (in->op == OP_DUP) {
        in->op = OP_OVER;
        return;
    }
    if (in->op == OP_OVER) {
        in->op = OP_PICK;
        in->kind = OPND_IMM;
        in->form = NATIVE_AUTO;
    }
    in->imm = (uint32_t)depth;
}

/* Checks, and with apply rewrites, the stack depths of entries [j, i) for one more word under
 * them: a depth that reaches below the words they made grows by one. */
static int deepen(Image *im, int j, int i, int apply)
{
    int height = 0;
    int k;

    for (k = j; k < i; k++) {
        Insn *in = &im->code[k];
        int pop;
        int push;
        int depth;

        segment_effect(in, &pop, &push, &depth);
        if (height < pop || (in->op == OP_SWAP && height < 2) || (in->op == OP_ROT && height < 3)) {
            return 0;
        }
        if (depth >= height) {
            if (depth + 1 > STACK_LOCALS_NEAR) {
                return 0;
            }
            if (apply) {
                reach_deeper(in, depth + 1);
            }
        }
        height += push - pop;
    }
    return height == 1;
}

/* The operation that takes its two operands the other way round, or OP_HALT. */
static Op swapped(Op op)
{
    switch (op) {
    case OP_ADD:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_MUL:
    case OP_EQ: return op;
    case OP_LT: return OP_GT;
    case OP_GT: return OP_LT;
    default: return OP_HALT;
    }
}

/* The 6-byte entries that reach an even half-word, less those that leave one, when the literal at
 * i moves to j: itself, and each in [j, i), which moves to the other half-word. */
static int gain(const Image *im, const char *par, int j, int i)
{
    int g = par[j] == 0;
    int k;

    for (k = j; k < i; k++) {
        if (is_long(&im->code[k])) {
            g += par[k] ? 1 : -1;
        }
    }
    return g;
}

/* Moves the odd LIT.long at i, when it feeds a commutative operation, before its other operand. */
static void order_one(Image *im, const char *par, int i)
{
    Insn lit = im->code[i];
    Insn *use = &im->code[i + 1];
    int j;

    if (use->fixed || use->op == OP_LABEL || swapped(use->op) == OP_HALT) {
        return;
    }
    j = segment_start(im, i);
    if (j < 0 || gain(im, par, j, i) <= 0 || !deepen(im, j, i, 0)) {
        return;
    }
    deepen(im, j, i, 1);
    memmove(&im->code[j + 1], &im->code[j], sizeof *im->code * (size_t)(i - j));
    im->code[j] = lit;
    use->op = swapped(use->op);
}

void image_order_literals(Image *im, int object)
{
    char *par = malloc((size_t)(im->count > 0 ? im->count : 1));
    int i;

    if (par == NULL) {
        abort();
    }
    parities(im, object, par);
    for (i = 1; i + 1 < im->count; i++) {
        const Insn *in = &im->code[i];

        if (in->op == OP_LIT && par[i] && !in->fixed && is_long(in)) {
            order_one(im, par, i);
        }
    }
    free(par);
}
