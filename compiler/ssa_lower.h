/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_SSA_LOWER_H
#define CONS32_COMPILER_SSA_LOWER_H

#include "ssa.h"
#include "stack_locals.h"

/* The state of step 2's lowering (ssa_lower_naive.c), shared with its plan of where each value
 * lives (ssa_lower_plan.c). Everything is in the arena of the SsaFunc. */
typedef struct SsaLower {
    SsaFunc *f;
    int *uses;      /* per value: its uses, by operations and by successors' parameters */
    int *left;      /* per value: the loads still to come */
    char *cross;    /* per value: used outside its block or passed to a block parameter */
    char *temp;     /* per value: kept on the stack from its definition to its one use */
    int *slot;      /* per value: its frame slot, or -1 */
    int *pslot;     /* per block parameter: the slot its predecessors store, or -1 */
    int *mark;      /* per value: 1 + the last block that passes it to a successor */
    int *pool;      /* the free slots of values that live within one block */
    int npool;
    int nslots;
    uint32_t frame; /* the frame bytes below which the slots lie */
    int *stack;     /* scratch for ssa_lower_settle_temps */
    Insn *out;      /* the new code, with room for all of it */
    int n;
    int enter;      /* the index in out of the ENTER, or -1 */
} SsaLower;

/* A stack word or variable parameter of a block, rather than the memory state's. */
int ssa_lower_is_var_param(const SsaOp *op);
/* A constant (LIT), which is written again at each use instead of being kept. */
int ssa_lower_is_constant(const SsaOp *op);
/* A value defined by an instruction, rather than a parameter, SSA_UNDEF or SSA_MEMORY. */
int ssa_lower_is_insn_value(const SsaOp *op);
/* The value that block b passes to parameter p of its successor s. */
int ssa_lower_passed(const SsaFunc *f, int b, int s, int p);

/* Allocates the state for f. ssa_lower_count_uses then counts every value's uses and marks the
 * candidates to stay on the stack. */
/* Maximum emitted entries that fit the target image, or -1. Use slots = -1 for naive lowering. */
int ssa_lower_room(const SsaFunc *f, int image_count, int slots);
void ssa_lower_setup(SsaLower *lo, SsaFunc *f, int room);
void ssa_lower_count_uses(SsaLower *lo);
/* Step 4's part of ssa_lower_settle_temps: scratch with room for every value, start (per entry of
 * the simulated stack: the operation in its block where that temporary's tree starts) and at (per
 * value: its operation's index in its block), and rev, which it fills (SsaLive.rev). */
typedef struct SsaTree {
    int *start;
    int *at;
    char *rev;
} SsaTree;

/* Settles which values of block b stay on the stack: a candidate in temp (per value) that is not
 * on top in operand order when its one use comes is cleared, to go to a slot instead. stack is
 * scratch with room for every value. Step 2's lowering and step 4's liveness (ssa_live.c) share
 * it, so both agree on which values are expression-shaped. Step 2 passes no tree. Step 4 passes
 * one and settles in tree order (ssa_settle.c): an operation takes every operand up to its last
 * temporary in place when the temporaries among them are on top in order and each leaf before one
 * (no value, a constant, or a value made before that temporary's tree starts) can be pushed where
 * that tree starts; its schedule (ssa_sched.c) pushes the leaf there. Failing that, a reversible
 * operation (below) with no leading temporary in place keeps its second operand when that is on
 * top, and its schedule pushes the first after it. A commutative operation or a signed compare
 * prefers that reversal, which holds no word longer. */
void ssa_lower_settle_temps(const SsaFunc *f, char *temp, int *stack, int b, SsaTree *tree);
/* An instruction with two operands whose order the schedule may reverse: not a RET. */
int ssa_lower_reversible(const SsaOp *op);
/* How an operation with code takes its two operands reversed (SSA_ORDER_*, below). */
int ssa_lower_order(int code);
/* Makes each label a pass gave a block (ssa_cfg_insert_block) a symbol of im, and points the jumps
 * to it there. */
void ssa_lower_bind_labels(SsaFunc *f, Image *im);
/* The position in block b of the last operation whose value b passes to a successor, or -1. */
int ssa_lower_last_passed(SsaLower *lo, int b);

/* Step 4 (docs/superpowers/specs/2026-11-30-compiler-ssa-design.md, "Step 4: stack allocation").
 * The function's own part of the data stack holds, bottom-up, nslots slot positions and then the
 * temporaries of the instruction at hand. The first arg_words positions are the words the caller
 * pushed (docs/adr/0034-stack-resident-locals.md), the rest are opened in the entry block, by
 * their first store or a LIT 0 (ssa_open.c), and dropped at each return, which first PUTs the
 * result over position 0. Block boundaries hold no temporaries: a word that crosses one is a block
 * parameter with a home, written by the parallel copy at each predecessor's exit (ssa_edges.c).
 * A slot at position p is PICK or PUT n with n = open - 1 - p + t under t temporaries (a PUT's or
 * XCH's top word counted). After the entry region every slot is open until a return block
 * closes its dead suffix before a call. The reach is at most STACK_LOCALS_NEAR. */

/* The schedule (ssa_sched.c): per reachable block, the steps the lowering writes, in order, where
 * each operand comes from and where each result goes. It is the one statement of the emission
 * order. The dry run (ssa_alloc.c), the interference walk (ssa_interfere.c), the opening scan
 * (ssa_open.c) and the emitter (ssa_lower.c) read it and nothing else, so a scheduling pass changes
 * the order of the steps, the copy point, a source or a result, and they all follow.
 *
 * ssa_sched_build makes one step per operation in block order. An operand that leads with a
 * temporary already on top in order (SsaLive.temp) is SSA_SRC_STACK, used in place; every other
 * is SSA_SRC_HOME, pushed from where it lives. A result that is a temporary is SSA_RES_STACK, any
 * other SSA_RES_POP. ssa_sched_resolve, once the homes are chosen, settles each SSA_SRC_HOME by
 * its value's home and each SSA_RES_POP to a slot, a frame word or a DROP. A step's operands are
 * on the stack, in order, when the operation runs: those in place first, then those pushed.
 *
 * Tree order: an operand in place may be a leaf (no value, a constant or a value with a home) that
 * an earlier step, where the tree of the next temporary starts, pushed early (SsaStep.pre), so the
 * operands come in the order of the expression and its temporaries need no slot. Only such pure
 * pushes move; no operation does. A step pushes its leaves after the exit copy at it, if any, and
 * before its own operands, with a->temps (per operation) counting the temporaries before them. */
enum {
    SSA_SRC_STACK,  /* already on the stack, in place */
    SSA_SRC_HOME,   /* pushed from its home, not resolved yet; emitted, it reaches no home */
    SSA_SRC_SLOT,   /* PICK, DUP or OVER of its slot position */
    SSA_SRC_FRAME,  /* LDL of its frame word */
    SSA_SRC_REMAKE, /* a constant: its LIT again */
    SSA_SRC_ZERO    /* LIT 0: no value (SSA_UNDEF or a missing operand) */
};
enum {
    SSA_RES_NONE,  /* no result, or a step with no code */
    SSA_RES_STACK, /* stays on the stack as a temporary */
    SSA_RES_POP,   /* leaves the stack, where to not resolved yet */
    SSA_RES_SLOT,  /* PUT to its slot position */
    SSA_RES_FRAME, /* STL to its frame word */
    SSA_RES_DROP   /* never used: DROP */
};

/* How a step's operation takes operands that the schedule pushes in another order than its own
 * (ssa_sched.c): as they are, for an operation that does not care which comes first; after a
 * SWAP; or as the reversed compare (LT for GT and GT for LT). */
enum {
    SSA_ORDER_SAME,
    SSA_ORDER_SWAP,
    SSA_ORDER_FLIP
};

typedef struct SsaUse {
    int value; /* the operand: a value, or -1 */
    char src;  /* SSA_SRC_* */
} SsaUse;

typedef struct SsaStep {
    int op;        /* the operation */
    SsaUse *uses;  /* its operands, in stack order */
    int nuses;
    SsaUse *pre;   /* leaves pushed before it, for later steps that take them in place */
    int npre;
    char emit;     /* 0 for an operation that writes no code here: ENTER, LEAVE or a constant */
    char result;   /* SSA_RES_* */
    char order;    /* SSA_ORDER_*: how the operation takes uses that are not in its own order */
    char close;    /* unused suffix of nslots to close before this step */
} SsaStep;

typedef struct SsaSched {
    SsaStep *steps; /* the block's steps in emission order */
    int n;
    int copy;       /* the step before which the exit copy goes; n for after the last */
} SsaSched;

typedef struct SsaAlloc {
    char *home;      /* per value: its SsaHome; SSA_HOME_TEMP for an unused value or none */
    int *where;      /* per value: a SLOT's position or a FRAME value's word below the frame, else -1 */
    int nslots;      /* the positions, at least the argument words, at most budget */
    int budget;      /* the positions the function may use (ssa_alloc_budget) */
    int need;        /* the most data-stack words a call to the function adds (Symbol.stack_need) */
    int nframe;      /* the frame words of the FRAME values, which share them as slots do */
    int *temps;      /* per operation: the temporaries on the stack before its operands load */
    int *exit_temps; /* per block: the temporaries on the stack at its exit copy */
    char *split;     /* per block ending in JZ: SSA_SPLIT_TARGET, SSA_SPLIT_NEXT or both */
    SsaSched *sched; /* per block: its schedule (above); empty for an unreachable block */
} SsaAlloc;

/* Allocates a->sched and builds the schedule of every reachable block (above). Needs
 * ssa_live_compute. */
void ssa_sched_build(SsaFunc *f, SsaAlloc *a);
/* Settles every source and result of the schedule by the homes in a (above). */
void ssa_sched_resolve(const SsaFunc *f, SsaAlloc *a);
/* The SSA_SRC_* that pushes value v from where a keeps it: SSA_SRC_HOME when it has no home. */
int ssa_sched_source(const SsaFunc *f, const SsaAlloc *a, int v);
/* The step of operation op, or NULL when its block has none (unreachable). */
const SsaStep *ssa_sched_find(const SsaFunc *f, const SsaAlloc *a, int op);
/* The operands of step s that are on the stack in place; 0 for NULL. */
int ssa_sched_stacked(const SsaStep *s);
/* The temporaries under step s's own operands while it runs: those before it and its leaves pushed
 * early, less the operands it takes in place. */
int ssa_sched_under(const SsaAlloc *a, const SsaStep *s);

/* A JZ block's exit copy cannot write the parameters of one successor when one of them is still
 * needed by the other successor, live into it or passed to its parameters, or read by the JZ: a
 * loop entered by a goto whose exit reads the header's old value, for example. That successor's
 * copy then leaves the exit copy: the fall-through's goes just after the JZ, and the target's into
 * a stub after the function that jumps on to the target, which the JZ reaches instead (the edge is
 * split). A JMPI whose copy would need a split is refused, and the function stays on the old
 * path. */
enum { SSA_SPLIT_TARGET = 1, SSA_SPLIT_NEXT = 2 };
/* ssa_edges.c: the successor block that block b's JZ jumps to; 1 when block b's copy into its
 * successor s is split off its exit copy; and ssa_edges_split, which sets a->split[b] and returns
 * 0 for a JMPI whose copy would need a split. */
int ssa_edges_target(const SsaFunc *f, int b);
int ssa_edges_is_split(const SsaFunc *f, const SsaAlloc *a, int b, int s);
int ssa_edges_split(const SsaFunc *f, SsaAlloc *a, int b);

/* ssa_alloc.c: builds the schedule (ssa_sched_build), chooses each value's home with
 * ssa_cost_choose and gives the slots and frame words, sharing one between values that do not
 * interfere (ssa_interfere.c), then resolves the schedule's sources and results by them. The
 * on-chip stack is a register file: values that do not fit the budget's positions or the near
 * depth go to the frame, the least used first. Needs ssa_live_compute. Sets f->alloc and returns
 * nslots, or -1, leaving f->alloc NULL, for a function it does not allocate: more argument words
 * than SSA_SLOTS_MAX, more values than SSA_ALLOC_VALUES_MAX, or a JMPI that needs a split. */
int ssa_alloc(SsaFunc *f);
/* The index of the operation of block b before which the exit copy goes: its branch (JMP, JZ or
 * JMPI), or nops when it has none. The schedule starts its copy point there. */
int ssa_alloc_copy_at(const SsaFunc *f, int b);

#define SSA_ALLOC_VALUES_MAX 2048
/* The most positions: a PICK of the bottom one under nothing is PICK 62, the near limit. */
#define SSA_SLOTS_MAX (STACK_LOCALS_NEAR + 1)
/* An operation the lowering writes out: not ENTER, LEAVE or a constant, which is made at its uses. */
int ssa_alloc_emitted(const SsaOp *op);

/* ssa_interfere.c: the values that need a home, their interference and their copy partners. */
typedef struct SsaGraph {
    int *index;      /* per value: its candidate index, or -1 */
    int *value;      /* per candidate: the value */
    int n;
    int words;       /* the 32-bit words of each row of bits */
    uint32_t *bits;  /* n rows: the candidates that interfere with each */
    int *pair;       /* copy partners, two candidates per pair: a parameter and a value passed to it */
    int npairs;
    int pair_cap;    /* the checked sum of predecessor counts over all parameters */
    int *reach;      /* per value: the most temporaries above it at any PICK, PUT or XCH of it */
    int *peak;       /* per operation: the most temporaries on the stack while it runs */
    int *tmax;       /* per candidate: the most temporaries at any point of its range */
    int *deep;       /* per candidate: the block of that point */
    int ncalls;
    int *call;       /* per call (CALL or CALLI): its operation */
    uint32_t *across; /* per call: the values live across it, f->live->words words each */
} SsaGraph;

/* Builds the candidates, the interference, the partners, tmax and deep of g from the dry run in a
 * and g's peaks. Sets g->n to -1 when there are more than SSA_ALLOC_VALUES_MAX candidates. */
void ssa_interfere(SsaFunc *f, const SsaAlloc *a, SsaGraph *g);
int ssa_interferes(const SsaGraph *g, int a, int b);

/* ssa_alloc_calls.c: the register budget and the calls. The budget is the positions left of the
 * 64 entries under VALUE_SSA_ENTRY_DEPTH callers' words and the function's peak of temporaries,
 * at most SSA_REG_CAP and SSA_SLOTS_MAX, and at least the argument words.
 * ssa_alloc_call_charges puts in charge, per candidate, the spill clocks its word costs under the
 * calls it is live across with nslots positions, weighted by each call's block: in full where the
 * call is known to pass the buffer (above the callers' words for a known callee, or a call of the
 * function to itself), SSA_CALL_SPILL_EIGHTHS eighths where an unknown callee might.
 * ssa_alloc_need is the function's Symbol.stack_need. */
int ssa_alloc_budget(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g);
/* 1 when f has an LDL, STL or LEAL that stays memory, so it keeps its frame whatever the homes. */
int ssa_alloc_frame_ops(const SsaFunc *f);
void ssa_alloc_call_charges(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g, int nslots,
                            int32_t *charge);
int ssa_alloc_need(const SsaFunc *f, const SsaAlloc *a, const SsaGraph *g);

/* ssa_alloc_order.c: renumbers the positions above the arguments in the order their first values
 * are made, so that the entry can open each with its first value (ssa_open.c), unless that would
 * take an access past the near reach. */
void ssa_alloc_order(SsaFunc *f, SsaAlloc *a, const SsaGraph *g);

/* ssa_lower.c: step 4's lowering, from f->alloc. Writes the function's new instructions in place of
 * its range [begin, end) of im: PICK, DUP and OVER read a slot, PUT writes one, LDL and STL reach a
 * FRAME value, and a constant's LIT is written again at each use. ENTER and LEAVE stay only for a
 * FRAME value or a frame access that stays memory. Returns nslots, or with im unchanged
 * -SSA_STEP4_NO_ENTER when the function does not start with ENTER (or has no allocation),
 * -SSA_STEP4_LEAVE when it has a LEAVE that no RET follows, -SSA_STEP4_FAR when it would reach a
 * slot past STACK_LOCALS_NEAR, or -SSA_STEP4_CHECK when a check of the lowering fails
 * (SsaEmit.fault); new labels may then have symbol ids, but none is in the image. */
int ssa_shuffle(Insn *code, int count);
int ssa_lower(SsaFunc *f, Image *im);

/* The state of the lowering, shared with the edge copies. */
typedef struct SsaEmit {
    SsaFunc *f;
    const SsaAlloc *a;
    Insn *out;
    int n;
    int cap;        /* the room of out */
    Insn spare;     /* written instead of out past its room */
    int t;          /* the temporaries on the stack */
    uint32_t frame; /* the frame bytes of the function's ENTER, below which FRAME values lie */
    int far;        /* set when an access would pass STACK_LOCALS_NEAR, or reach no home */
    int fault;      /* set when a check fails: out would pass cap, or a LIT 0 opening would come
                     * under temporaries; the function then stays on the old path */
    int open;       /* positions currently present, below the temporaries */
    int elide;      /* the value whose store opens the next position instead (ssa_open.c), or -1 */
    char *region;   /* per block: in the entry's region, where positions are still being opened */
    int *open_out;  /* per block: the positions open at its exit */
    int *close_from; /* per block: returning tail root plus one, or zero */
    char *placed;   /* per parameter: already pushed to its position by ssa_open_copy */
} SsaEmit;

/* ssa_emit.c. ssa_emit_next is the next entry of out, or with fault set, once out is full, a
 * spare one that is not kept. ssa_emit appends a new instruction with no reference and no access
 * class. */
Insn *ssa_emit_next(SsaEmit *e);
Insn *ssa_emit(SsaEmit *e, Op op, uint32_t imm);
/* The instruction of op: the one it was lifted from, or one made from its fields when a pass made
 * the operation (a folded LIT, a JZ settled into a JMP). */
Insn ssa_emit_insn(const SsaFunc *f, const SsaOp *op);
/* The n of a PICK, PUT or XCH of slot position pos under the temporaries on the stack and the open
 * positions; one past STACK_LOCALS_NEAR, or a position not open, sets far. ssa_emit_pick pushes
 * the word at pos: DUP, OVER or PICK. */
uint32_t ssa_emit_depth(SsaEmit *e, int pos);
void ssa_emit_pick(SsaEmit *e, int pos);
/* Pushes the value v as source src says (SSA_SRC_*, not SSA_SRC_STACK); SSA_SRC_HOME sets far. */
void ssa_emit_source(SsaEmit *e, int v, int src);
/* Pushes the value v from its home, a constant's LIT or 0 for no value. */
void ssa_emit_load(SsaEmit *e, int v);
/* Pops the top word, the result v, as res says (SSA_RES_SLOT, _FRAME or _DROP; others set far). */
void ssa_emit_result(SsaEmit *e, int v, int res);
/* Pops the top word into the home of v. */
void ssa_emit_store(SsaEmit *e, int v);
/* Swaps the top word with the home of v. */
void ssa_emit_exchange(SsaEmit *e, int v);
/* 1 when values a and b have the same SLOT or FRAME word. */
int ssa_emit_same_home(const SsaEmit *e, int a, int b);

/* ssa_open.c: the entry and its region (the blocks that each have one predecessor in the region,
 * after it, and no parameter) open the positions above the arguments as they go. ssa_open_start
 * begins with the arguments open (all of them when a jump reaches the entry). ssa_open_enter and
 * ssa_open_leave carry what is open into and out of each block. ssa_open_stretch, at operation i
 * of block b with no temporaries, closes dead slots ahead of calls in a returning tail. In the
 * entry region it then opens with LIT 0 what the code up to the next such
 * point needs, and sets elide when that code ends by storing a value to the next position, which
 * then stays where it is. ssa_open_copy writes block b's exit copy, first opening the rest: each
 * position with the value of the successor's parameter that lives there when it can. ssa_open_all
 * opens the rest with LIT 0. */
int ssa_open_reaches(const SsaEmit *e, const SsaStep *s, int *opens, int *value);
void ssa_close_plan(SsaEmit *e);
void ssa_open_start(SsaEmit *e);
void ssa_open_enter(SsaEmit *e, int b);
void ssa_open_leave(SsaEmit *e, int b);
void ssa_open_stretch(SsaEmit *e, int b, int i);
void ssa_open_copy(SsaEmit *e, int b);
void ssa_open_all(SsaEmit *e);

/* ssa_edges.c: the parallel copy of block b into the parameters of its successor only, or with
 * only -1 into those of every successor whose copy is not split off: its exit copy. */
void ssa_edges_copy(SsaEmit *e, int b, int only);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
