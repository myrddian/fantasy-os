#ifndef CONS32_COMPILER_SSA_H
#define CONS32_COMPILER_SSA_H

#include "arena.h"
#include "buffer.h"
#include "emit.h"

/*
 * The SSA optimiser's view of one function (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md, step 1). The control-flow graph is built over the function's instruction range
 * [begin, end) of the image. Block 0 is the entry. Everything lives in the arena of the
 * SsaFunc and is released by ssa_func_free.
 *
 * Step 2 lifts the stack code into SSA form (ssa_lift). Every instruction other than a label, a
 * NOP or a stack permutation (DUP, DROP, SWAP, OVER, ROT, PICK, XCH, PUT) becomes an operation,
 * and each operation's id names the value it defines, if any. Stack words live across a block
 * boundary become parameters of the block, which take the predecessors' exit stacks in order:
 * the same thing as phis.
 */

/* Operation codes beyond Op. */
enum {
    SSA_PARAM = OP_LABEL + 1, /* a block parameter: imm is its stack position, bottom first */
    SSA_UNDEF                 /* a value no path defines */
};

typedef struct SsaOp {
    int code;        /* an Op, SSA_PARAM or SSA_UNDEF */
    int nargs;
    int *args;       /* operand value ids, the deepest stack word first */
    uint32_t imm;    /* the instruction's operand, as in Insn */
    OperandKind kind;
    int ref;
    uint8_t access;  /* InsnAccess of a load or store */
    int mem_in;      /* memory states, 0 until they are threaded (step 2, "Memory") */
    int mem_out;
    int block;
    int id;          /* the index in SsaFunc.ops, which is also the value's name */
    int nres;        /* 1 when the operation pushes a value, else 0 */
    uint8_t effect;  /* the Insn recorded its stack effect (a CALL, CALLI or native op) */
} SsaOp;

typedef struct SsaBlock {
    int first;       /* the instruction range [first, end) of the image */
    int end;
    int *preds;      /* predecessor block indices, without duplicates */
    int npreds;
    int *succs;      /* successor block indices, without duplicates */
    int nsuccs;
    int idom;        /* immediate dominator; -1 for the entry and for unreachable blocks */
    int loop_header; /* the innermost natural loop's header block, or -1 outside any loop */
    int loop_depth;  /* how many natural loops contain the block */
    int irreducible; /* 1 when the block lies on a cycle with more than one entry */
    int *params;     /* SSA_PARAM value ids, the deepest stack word first */
    int nparams;
    int *ops;        /* the block's operations in order, parameters excluded */
    int nops;
    int *exit_stack; /* the value ids of the stack words live out, bottom first */
    int exit_depth;
} SsaBlock;

typedef struct SsaFunc {
    Arena arena;
    Image *im;
    int begin;
    int end;
    SsaBlock *blocks;
    int nblocks;
    int *rpo;       /* reachable blocks in reverse post-order, the entry first */
    int nrpo;
    int *rpo_index; /* the position of each block in rpo, or -1 when unreachable */
    int *sym_pos;   /* per image symbol: the entry index of its label in range, or -1 */
    int *sym_block; /* per image symbol: the block holding that label, or -1 */
    SsaOp *ops;     /* every operation of the function, by id */
    int nops;
    int ops_cap;
    /* Set by the caller after ssa_cfg_build, which zeroes them, and before ssa_lift. */
    int arg_words;    /* the words the caller pushed: the entry block's parameters */
    int result_words; /* the words a return leaves */
    int is_interrupt;
    int is_variadic;
} SsaFunc;

/* Why a function stays on the old path (step 2, "Refusals"). */
typedef enum SsaRefusal {
    SSA_OK,
    SSA_REFUSE_FIXED,     /* an instruction of a HolyC32 asm block */
    SSA_REFUSE_CONTEXT,   /* a raw context or interrupt operation */
    SSA_REFUSE_JMPI,      /* a JMPI whose targets are unknown */
    SSA_REFUSE_EFFECT,    /* no known stack effect, or a join of unequal depths */
    SSA_REFUSE_INTERRUPT, /* an interrupt handler */
    SSA_REFUSE_VARIADIC,  /* a variadic function */
    SSA_REFUSE_DEPTH,     /* a stack underflow, or a return that leaves the wrong number of words */
    SSA_REFUSE_COUNT
} SsaRefusal;

/* Builds the blocks and edges of image entries [begin, end). Returns 0 when a JMPI has no
 * known switch table (the shape of codegen_switch.c), else 1. */
int ssa_cfg_build(SsaFunc *f, Image *im, int begin, int end);

/* Cooper, Harvey and Kennedy over reverse post-order: fills idom. */
void ssa_dom_compute(SsaFunc *f);

/* 1 when block a dominates block b (every block dominates itself); 0 for unreachable blocks. */
int ssa_dominates(const SsaFunc *f, int a, int b);

/* Natural loops from back edges: sets loop_header, loop_depth and irreducible. Needs
 * ssa_dom_compute first. */
void ssa_loops_find(SsaFunc *f);

void ssa_func_free(SsaFunc *f);

/* ssa_lift.c: lifts the stack code of the analysed function (ssa_cfg_build, ssa_dom_compute,
 * ssa_loops_find) into SSA form, block by block in reverse post-order. On a refusal the partial
 * result is left for ssa_func_free. */
SsaRefusal ssa_lift(SsaFunc *f);

/* Appends an operation of code with room for nargs operands to block, and returns its id.
 * Earlier SsaOp pointers become invalid. */
int ssa_new_op(SsaFunc *f, int code, int nargs, int block);

/* ssa_lift_stack.c: lifts the instructions of block b from the entry stack stack[0, depth), in
 * room for cap words, and sets the block's operations and exit stack. */
SsaRefusal ssa_lift_block(SsaFunc *f, int b, int *stack, int depth, int cap);

/* ssa_dump.c: the text form of a lifted function, for --ssa-dump and the tests. */
void ssa_dump(const SsaFunc *f, const char *name, Buffer *out);
const char *ssa_refusal_name(SsaRefusal r);

#endif
