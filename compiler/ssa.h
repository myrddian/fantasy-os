/* Copyright (c) 2026 Enzo Reyes. GNU Lesser General Public License, version 3 or later. See COPYING.LESSER. */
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
 *
 * Word locals that only LDL and STL of their exact offset reach become SSA variables
 * (ssa_vars.c): an LDL is a use of the variable's current value and an STL a definition, and
 * where definitions meet the block takes an SSA_PHI parameter after its stack parameters (Braun et
 * al. 2013). The memory state is one more such variable (ssa_memory.c): every operation that may
 * touch memory reads the current state in mem_in, and one that may change it, or a fresh or device
 * access, names itself in mem_out as the next state.
 */

/* Operation codes beyond Op. */
enum {
    SSA_PARAM = OP_LABEL + 1, /* a block parameter: imm is its stack position, bottom first */
    SSA_UNDEF,                /* a value no path defines */
    SSA_PHI,                  /* a variable's block parameter: imm is its frame offset, or
                               * SSA_MEMORY_VAR; args the value from each predecessor, by preds
                               * index, or -1 from an unreachable one */
    SSA_MEMORY                /* the memory state at entry */
};

/* The imm of the memory state's SSA_PHI. */
#define SSA_MEMORY_VAR 0x80000000u

/* What a load or store reaches (ssa_memory.c). A range is [base_lo, base_hi) in bytes. */
typedef enum SsaBase {
    SSA_BASE_NONE,    /* not a load or store */
    SSA_BASE_SYMBOL,  /* from the address of symbol base_ref; INT32_MAX ends an unknown range */
    SSA_BASE_FRAME,   /* frame offsets; INT32_MIN to INT32_MAX when unknown */
    SSA_BASE_POINTER  /* anywhere a pointer may reach */
} SsaBase;

typedef struct SsaOp {
    int code;        /* an Op, SSA_PARAM or SSA_UNDEF */
    int nargs;
    int *args;       /* operand value ids, the deepest stack word first */
    uint32_t imm;    /* the instruction's operand, as in Insn */
    OperandKind kind;
    int ref;
    uint8_t access;  /* InsnAccess of a load or store */
    int mem_in;      /* the memory state read, or -1: a state is the id of the operation that
                      * made it, an SSA_PHI of the memory or SSA_MEMORY */
    int mem_out;     /* the state this operation makes (its own id), or -1 */
    int block;
    int id;          /* the index in SsaFunc.ops, which is also the value's name */
    int nres;        /* 1 when the operation pushes a value, else 0 */
    uint8_t effect;  /* the Insn recorded its stack effect (a CALL, CALLI or native op) */
    uint8_t base;    /* SsaBase of a load or store */
    uint8_t address_uses; /* fresh accesses to this symbol address in its defining block */
    int base_ref;
    int32_t base_lo;
    int32_t base_hi;
    int insn;        /* the image entry it was lifted from, or -1 */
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
    int *params;     /* SSA_PARAM ids, the deepest stack word first, then SSA_PHI ids */
    int nparams;
    int params_cap;
    int *ops;        /* the block's operations in order, parameters excluded */
    int nops;
    int *exit_stack; /* the value ids of the stack words live out, bottom first */
    int exit_depth;
    int label;       /* a label a pass made for the block, written before its own, or -1 */
} SsaBlock;

/* Loads a pass names in the --ssa-report, by id. */
typedef struct SsaLoadList {
    int *ids;
    int n;
    int cap;
} SsaLoadList;

typedef struct SsaFunc {
    Arena arena;
    Image *im;
    int begin;
    int end;
    SsaBlock *blocks;
    int nblocks;
    int bad_branch; /* a direct branch could leave the range being lifted */
    int *rpo;       /* reachable blocks in reverse post-order, the entry first */
    int nrpo;
    int *rpo_index; /* the position of each block in rpo, or -1 when unreachable */
    int *sym_pos;   /* per image symbol: the entry index of its label in range, or -1 */
    int *sym_block; /* per image symbol: the block holding that label, or -1 */
    int nsyms;      /* the entries of sym_pos and sym_block */
    SsaOp *ops;     /* every operation of the function, by id */
    int nops;
    int ops_cap;
    /* Set by the caller after ssa_cfg_build, which zeroes them, and before ssa_lift. */
    int arg_words;    /* the words the caller pushed: the entry block's parameters */
    int result_words; /* the words a return leaves */
    int is_interrupt;
    int keep_frame; /* --frames keeps the caller chain for debugging */
    int is_variadic;
    int self; /* the function's own image symbol, which a recursive CALL names; -1 when unknown */
    const int32_t *slots; /* the frame offsets of the word locals, which may become variables */
    int nslots;
    /* Set by ssa_lift. */
    struct SsaVars *vars; /* the variables while lifting (ssa_vars.c) */
    int undef;            /* the SSA_UNDEF value, or -1 */
    int memory;           /* the SSA_MEMORY state, or -1 */
    /* Counts of the step 3 passes, for --ssa-report. */
    int folded;   /* values ssa_sccp made constants */
    int branches; /* branches on a constant ssa_sccp settled */
    int removed;  /* operations and parameters ssa_dce removed */
    int reused;    /* tracked loads ssa_gvn found redundant with a dominating load */
    int forwarded; /* tracked loads ssa_gvn gave a dominating store's value */
    int hoisted;   /* operations other than constants ssa_licm moved out of a loop */
    SsaLoadList loop_loads; /* the loads of those whose value comes around a back edge */
    SsaLoadList licm_loads; /* the loads ssa_licm moved out of a loop */
    struct SsaLive *live;   /* set by ssa_live_compute */
    struct SsaAlloc *alloc; /* set by ssa_alloc (ssa_lower.h) */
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
    SSA_REFUSE_BRANCH,    /* a direct branch whose named target is outside the function */
    SSA_REFUSE_SIZE,      /* a table exceeds its index or target allocation range */
    SSA_REFUSE_COUNT
} SsaRefusal;

/* Builds the blocks and edges of image entries [begin, end). Returns 0 for an unresolved
 * branch or jump table. Such a function must stay on the ordinary path. */
int ssa_cfg_build(SsaFunc *f, Image *im, int begin, int end);

/* Cooper, Harvey and Kennedy over reverse post-order: fills idom. */
void ssa_dom_compute(SsaFunc *f);

/* 1 when block a dominates block b (every block dominates itself); 0 for unreachable blocks. */
int ssa_dominates(const SsaFunc *f, int a, int b);

/* Natural loops from back edges: sets loop_header, loop_depth and irreducible. Needs
 * ssa_dom_compute first. A block on a cycle with several entries is irreducible; it counts in no
 * loop of its own, but one inside a natural loop still has that loop's header and depth. */
void ssa_loops_find(SsaFunc *f);

/* Marks in member (nblocks entries) the blocks of the natural loop of header h, with work
 * (nblocks entries) as scratch, and returns how many there are. */
int ssa_loop_members(const SsaFunc *f, int h, char *member, int *work);

/* The preheader of loop header h of a lifted function: its one predecessor from outside the loop
 * when that has no other successor, else a new block (ssa_cfg_insert_block) placed just before h,
 * which every outside predecessor reaches instead and which falls into h. Returns -1, changing
 * nothing, for the entry, for a header that takes stack words or that a switch table or a loop
 * block falling through reaches, and when h has no outside predecessor. */
int ssa_loop_preheader(SsaFunc *f, int h);

void ssa_func_free(SsaFunc *f);

/* ssa_cfg_edit.c: changes to the edges of a lifted function. ssa_cfg_remove_edge takes the edge
 * b -> s out of both lists, with the value of each SSA_PHI of s from b. ssa_cfg_refresh then
 * numbers the blocks again, takes every edge of a block no longer reachable out, and computes the
 * dominators and loops again. */
void ssa_cfg_remove_edge(SsaFunc *f, int b, int s);
void ssa_cfg_refresh(SsaFunc *f);
/* Makes an empty block at index at, with a new label, and moves the blocks from at on up by one,
 * which keeps the layout order of the blocks their index order. It has no edges, and the order,
 * dominators and loops are stale until ssa_cfg_refresh. */
int ssa_cfg_insert_block(SsaFunc *f, int at);
/* ssa_cfg.c: the reverse post-order of the blocks reachable from the entry. */
void ssa_cfg_number(SsaFunc *f);

/* ssa_lift.c: lifts the stack code of the analysed function (ssa_cfg_build, ssa_dom_compute,
 * ssa_loops_find) into SSA form, block by block in reverse post-order. On a refusal the partial
 * result is left for ssa_func_free. */
SsaRefusal ssa_lift(SsaFunc *f);
/* Raw machine context and interrupt operations shared with inliner eligibility. */
int ssa_is_context(Op op);

/* Makes an operation of code with room for nargs operands in block, and returns its id. It is
 * on no list. Earlier SsaOp pointers become invalid. */
int ssa_new_op(SsaFunc *f, int code, int nargs, int block);

/* Appends a new parameter of code (SSA_PARAM or SSA_PHI) to block b and returns its id. */
int ssa_add_param(SsaFunc *f, int b, int code);

/* ssa_lift_stack.c: lifts the instructions of block b from the entry stack stack[0, depth), in
 * room for cap words, and sets the block's operations and exit stack. */
SsaRefusal ssa_lift_block(SsaFunc *f, int b, int *stack, int depth, int cap);

/* ssa_vars.c: frame slots as SSA variables, by Braun et al. (2013), "Simple and Efficient
 * Construction of SSA Form". Variable nvars is the memory state. ssa_vars_begin keeps the slots
 * that qualify and seals the entry. Blocks are filled in reverse post-order: after each one,
 * ssa_vars_filled seals the successors whose reachable predecessors are all filled. Then
 * ssa_vars_finish removes the trivial parameters and renames their uses. */
SsaRefusal ssa_vars_begin(SsaFunc *f);
/* Row-major element count, or -1 if its indices or 32-bit allocation size would overflow. */
int ssa_table_count(uint32_t rows, uint32_t columns, size_t element_bytes);
/* The variable that an LDL or STL reaches, or -1 when it stays a memory access. */
int ssa_vars_find(const SsaFunc *f, const Insn *in);
int ssa_vars_memory(const SsaFunc *f);
int ssa_vars_read(SsaFunc *f, int var, int b);
void ssa_vars_write(SsaFunc *f, int var, int b, int value);
void ssa_vars_filled(SsaFunc *f, int b);
/* The value of var where no definition reaches: SSA_MEMORY or SSA_UNDEF, made once. */
int ssa_vars_entry(SsaFunc *f, int var);
int ssa_vars_undef(SsaFunc *f);
/* ssa_vars_trivial.c */
void ssa_vars_finish(SsaFunc *f);

/* ssa_memory.c: threads the memory state through operation id of block b as it is lifted, and
 * records the bases once the values are final. */
void ssa_memory_step(SsaFunc *f, int b, int id);
void ssa_memory_bases(SsaFunc *f);
/* 1 when the store or other effect may change the bytes that load reads. */
int ssa_memory_clobbers(const SsaOp *store_or_call, const SsaOp *load);

/* ssa_lower_naive.c: step 2's lowering. Writes the lifted function's new instructions in place of
 * its range [begin, end) of im: operations in block order, a value with one use that is consumed
 * next in stack order kept on the stack, any other value stored to a fresh frame slot and loaded
 * at each use, and block parameters stored by each predecessor. The fresh slots are the n words
 * below the frame that the function's ENTER gave, whose size grows to cover them. Returns n, or
 * -1 when the function has a shape it does not lower, with im unchanged. */
int ssa_lower_naive(SsaFunc *f, Image *im);

/* ssa_fold.c: the result of operation code on constant operands a and b (b unused by NEG and
 * NOT), in CONS-32 arithmetic (spec/isa/native-v2.md). Returns 0, leaving out alone, for a
 * division or remainder by zero, which must trap at run time, and for an operation it does not
 * fold. ssa_fold_arity is the operands of an operation ssa_fold folds, else 0. */
int ssa_fold(int code, uint32_t a, uint32_t b, uint32_t *out);
int ssa_fold_arity(int code);

/* Step 3 (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md). Each returns the number of
 * changes it made and adds them to the counts of f.
 * ssa_sccp.c: conditional constant propagation (Wegman and Zadeck): a value that is the same
 * constant on every path that runs becomes a LIT, a JZ on a constant becomes a JMP or goes, and
 * the blocks no path reaches leave the graph.
 * ssa_dce.c: removes the pure operations and the parameters whose values nothing that stays uses.
 * Loads, stores, calls, divisions and every operation on the memory chain stay. */
int ssa_sccp(SsaFunc *f);
int ssa_dce(SsaFunc *f);
/* ssa_gvn.c: global value numbering over the dominator tree. A pure operation, a division with the
 * same operands, or a tracked load of the same address and memory state as a dominating one is
 * that value and goes. A tracked load whose bytes a dominating tracked store to a known symbol or
 * frame range wrote, with nothing between that clobbers them, takes the stored value. */
int ssa_gvn(SsaFunc *f);
/* ssa_licm.c: loop-invariant code motion, innermost loops first. A pure operation whose operands
 * are all invariant moves to the loop's preheader (ssa_loop_preheader), and so does a tracked load
 * of an invariant address that no operation of the loop may clobber. A load or a division moves
 * only when it runs on every entry to the loop before anything else that may trap or touch memory:
 * from the header, after nothing else that stays. A loop with an irreducible block is left. */
int ssa_licm(SsaFunc *f);

/* ssa_refuse.c: adds load to list, once. */
void ssa_load_list_add(SsaFunc *f, SsaLoadList *list, int load);

/* ssa_live.c: liveness of a lifted function, for step 4's stack allocation. The values are the
 * operations that push a word and the stack and variable parameters of the blocks; the memory
 * state, SSA_UNDEF and the parameters removed as trivial are not. A value passed to a successor's
 * parameter is used at the predecessor's exit, as a phi's operand is. Positions number the blocks
 * in their layout (index) order: block b's parameters are defined at pos[b], its operations follow
 * at pos[b] + 1 on, and pos[b] + nops + 1 is its exit, where it passes values to its successors.
 * A block parameter's home is written in each predecessor by one parallel copy at its exit: after
 * its last operation that is not a branch, and before its branch (JMP, JZ or JMPI) if it has one,
 * which may still read values. A JZ's copy that would overwrite a parameter its other successor
 * still needs runs after the JZ or in a stub on its edge instead (ssa_edges.c). The range [start,
 * end] is a hull in layout order and covers each predecessor's last operation and exit for a
 * parameter, a conservative overlap for diagnostics and tests; step 4 shares homes by SSA
 * interference at each definition and copy (ssa_interfere.c), not by these hulls. */
typedef struct SsaLive {
    int words;        /* the 32-bit words of each block's set */
    uint32_t *in;     /* per block, words apart: the values live on entry, its parameters not */
    uint32_t *out;    /* per block, words apart: the values live on exit, those it passes on too */
    int *pos;         /* per block: the position of its parameters */
    int *start;       /* per value: its live range [start, end] in positions, the span of every */
    int *end;         /* position where it is live; -1 for what is not a value */
    int *uses;        /* per value: the operations and successors' parameters that use it */
    uint32_t *weight; /* per value: those uses, each at its block's weight */
    char *temp;       /* per value: expression-shaped: one use, in its block, consumed in stack
                       * order (ssa_lower_settle_temps), so it stays a plain stack temporary */
    char *rev;        /* per operation: takes its two operands reversed (ssa_lower_settle_temps) */
} SsaLive;

/* Computes f->live over the reachable blocks. Needs ssa_loops_find for the weights. */
int ssa_live_compute(SsaFunc *f);
int ssa_live_in(const SsaFunc *f, int b, int v);
int ssa_live_out(const SsaFunc *f, int b, int v);

/* Four uses in the same straight-line block cover making, opening and closing an address slot. */
#define SSA_ADDRESS_USES_MIN 4
void ssa_cost_mark_addresses(SsaFunc *f);

/* Measured clocks for the two widths of LIT. */
extern const int ssa_cost_lit_long;
extern const int ssa_cost_lit_short;

/* How often block runs relative to the function's entry: 8 to the power of its loop depth, up to
 * 4 levels, as ADR 0034 weighs a local's uses. Every weight the cost model and the allocator use
 * comes from here, so a future --profile-use can replace this body with measured block counts. */
uint32_t ssa_block_weight(const SsaFunc *f, int block);

/* Where a value lives under step 4's lowering. */
typedef enum SsaHome {
    SSA_HOME_TEMP,   /* a plain stack temporary: expression-shaped, or never used */
    SSA_HOME_SLOT,   /* a data-stack slot below the temporaries, read by PICK, written by PUT */
    SSA_HOME_REMAKE, /* its defining LIT or LEAL written again at each use */
    SSA_HOME_FRAME   /* a frame word, LDL and STL: the last resort */
} SsaHome;

/* The home of value, which ssa_live_compute has seen. reach is the n of the PICK, PUT or XCH that
 * reaches the value at its deepest access (a PUT's stored word counted): past STACK_LOCALS_NEAR it
 * goes to the frame. depth is the function's total own stack depth, its other slots and its
 * temporaries, at the deepest point of the value's range, and deep_block the block of that point,
 * whose weight scales the spill charge of holding the value's one word there. calls is the spill
 * charge of the value's word under the calls it is live across, in weighted clocks (not negative),
 * and fixed what giving the function a frame would add (ssa_cost_frame_fixed), 0 once it has one.
 * A value that does not keep a slot goes to the frame, or is made again when it is an address
 * (LEAL or a symbol literal): ssa_cost_spill_home. */
SsaHome ssa_cost_choose(const SsaFunc *f, int value, int reach, int depth, int deep_block,
                        int32_t calls, int32_t fixed);
SsaHome ssa_cost_spill_home(const SsaFunc *f, int value);
/* The clocks of ENTER and LEAVE at the entry's weight when f has no LDL, STL or LEAL that keeps its
 * frame, else 0. */
int32_t ssa_cost_frame_fixed(const SsaFunc *f);

/* ssa_dump.c: the text form of a lifted function, for --ssa-dump and the tests. */
void ssa_dump(const SsaFunc *f, const char *name, Buffer *out);

/* What step 4 did with a lifted function on the SSA path: lowered it, or left it on the old path
 * because ssa_alloc refused it, or because ssa_lower refused it, for want of an ENTER at its
 * start, a LEAVE not just before its RET, an access past the near reach, or a failed check of the
 * lowering (ssa_lower.h, SsaEmit.fault). */
typedef enum SsaStep4 {
    SSA_STEP4_LOWERED,
    SSA_STEP4_ALLOC,
    SSA_STEP4_NO_ENTER,
    SSA_STEP4_LEAVE,
    SSA_STEP4_FAR,
    SSA_STEP4_CHECK,
    SSA_STEP4_NORMAL, /* the normal candidate won the cost comparison */
    SSA_STEP4_COUNT
} SsaStep4;

/* ssa_refuse.c: refusal names and the --ssa-report counts. */
typedef struct SsaReport {
    int lifted;
    int refused[SSA_REFUSE_COUNT];
    int folded;   /* the step 3 counts of SsaFunc, over every lifted function */
    int branches;
    int removed;
    int reused;
    int forwarded;
    int hoisted;
    int step4[SSA_STEP4_COUNT];
} SsaReport;

const char *ssa_refusal_name(SsaRefusal r);
/* Counts one function f and prints its line to out: "ssa: NAME refused REASON", or
 * "ssa: NAME lifted arena BYTES folded F branches B removed R reused L forwarded S hoisted H" with
 * the peak bytes of its arena and the counts of the step 3 passes, then "ssa: NAME gvn-loop
 * OBJECT" for each load whose value ssa_gvn brought around a back edge and "ssa: NAME licm OBJECT"
 * for each load ssa_licm moved out of a loop. */
void ssa_report_function(SsaReport *r, const char *name, SsaRefusal why, const SsaFunc *f,
                         Buffer *out);
/* Counts step 4's outcome for function NAME and, unless it was lowered, prints
 * "ssa: NAME step4 alloc|no-enter|leave|far|check" to out. */
void ssa_report_step4(SsaReport *r, const char *name, SsaStep4 outcome, Buffer *out);
/* "ssa: lifted N refused M (REASON K ...) folded F branches B removed R reused L forwarded S
 * hoisted H", with each reason that refused a function, then, when step 4 ran,
 * "ssa: step4 lowered N alloc N no-enter N leave N far N check N". */
void ssa_report_total(const SsaReport *r, Buffer *out);

#endif
