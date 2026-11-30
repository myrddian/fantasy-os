#ifndef CONS32_COMPILER_SSA_H
#define CONS32_COMPILER_SSA_H

#include "arena.h"
#include "emit.h"

/*
 * The SSA optimiser's view of one function (docs/superpowers/specs/2026-11-30-compiler-ssa-
 * design.md, step 1). The control-flow graph is built over the function's instruction range
 * [begin, end) of the image. Block 0 is the entry. Everything lives in the arena of the
 * SsaFunc and is released by ssa_func_free.
 */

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
} SsaFunc;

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

#endif
