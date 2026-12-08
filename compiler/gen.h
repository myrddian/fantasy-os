/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_GEN_H
#define CONS32_COMPILER_GEN_H

#include "codegen.h"
#include "loop_stack.h"
#include "ssa.h"

/*
 * Code generator internals, shared by the codegen*.c files. Conventions:
 * - gen_expr pushes an expression's value: one canonical word for a scalar, the address for a
 *   record (struct or union), nothing for void (spec/abi/c-calling-v1.md#values-in-words).
 * - Between statements the function's part of the data stack holds no temporaries.
 * - Every automatic object has a 4-aligned frame slot at a negative offset from FP. After the
 *   function is generated, codegen_stack_locals.c may move word locals that are only read and
 *   written onto the data stack, beneath the temporaries (docs/adr/0034-stack-resident-locals.md).
 */

typedef enum Helper { HELPER_COPY4, HELPER_COPY1, HELPER_ZERO4, HELPER_COUNT } Helper;

/* A loop or switch that break or continue may name. */
typedef struct Jump {
    const Node *target;
    int break_id;
    int continue_id;
} Jump;

/* An active switch: its case labels in source order. */
typedef struct Switch {
    const Node **cases;
    int *ids;
    int count;
    int pos;
    int default_id;
} Switch;

typedef struct Gen {
    Program *prog;
    Image *im;
    int *ids;       /* program id -> image id, or -1 */
    int32_t *slots; /* program id -> frame offset of a local */
    Obj *fn;
    uint32_t frame; /* frame bytes allocated so far in fn */
    int32_t ret_slot;   /* the result pointer of a record-returning function */
    int32_t va_slot;    /* the variadic base */
    int32_t count_slot; /* the variadic word count during the prologue */
    Jump *jumps;
    int jump_count;
    int jump_cap;
    Switch *switches;
    int switch_count;
    int switch_cap;
    Node **spine; /* scratch for walking left-deep operator chains without recursion */
    int spine_len;
    int spine_cap;
    int helpers[HELPER_COUNT]; /* image ids, or -1 until first used */
    int object; /* -c: __cc_entry replaces the startup and externals may stay undefined */
    int no_start; /* -nostart: the program must define _start */
    int keep_frames;
    int frameless_leaves;
    int inline_static_leaves;
    int auto_inline;
    int inline_scan;     /* record each direct call's instruction index for the planner */
    int inline_planned;  /* ND_CALL.value now holds its selection */
    int inline_depth;
    int inline_exit;     /* join label of an expanded body */
    int inline_copies;   /* bounded including nested forced calls, reset per function */
    int32_t *inline_slots; /* private word locals of all copies in the current function */
    int inline_count;
    int inline_cap;
    int stack_locals; /* move word locals onto the data stack (codegen_stack_locals.c) */
    int value_reuse;  /* with stack_locals, hold reused values on the stack (codegen_value_reuse.c) */
    int ssa;          /* CODEGEN_SSA bits: the path, the dump, the report */
    SsaReport ssa_report; /* the --ssa-report counts (codegen_ssa.c) */
    uint32_t ssa_frame; /* the frame below which the SSA lowering's slots lie */
    int ssa_slots;      /* the word slots of the function the SSA path lowered, or 0 */
    int *stack_labels; /* scratch: label positions in the function being rewritten */
    int stack_label_cap;
    LoopStacks *loop_stack;
} Gen;

/* codegen.c */
void gen_op(Gen *g, Op op);
void gen_imm(Gen *g, Op op, uint32_t v);
void gen_jump(Gen *g, Op op, int id);
int gen_new_label(Gen *g);
void gen_label(Gen *g, int id);
int32_t gen_frame_alloc(Gen *g, int size);
int32_t gen_slot(Gen *g, const Obj *obj);
void gen_internal_error(const Node *n, const char *what);
void *gen_grow(void *data, int *cap, int need, size_t size);
int gen_spine_push(Gen *g, Node *n);

/* Raw function emission for the inliner scan and the final compilation. */
int gen_raw_function(Gen *g, Obj *fn, int *marker);
void gen_inline_plan(Gen *g);
void gen_inline_body(Gen *g, Obj *callee, const Node *site);

/* codegen_stack_locals.c */
struct StackFunction;
void gen_set_effect(Gen *g, int index, int pop, int push);
int gen_stack_locals(Gen *g, int enter, int marker);
/* The function's own peephole pass over its code from index enter, with the prologue marker of
 * gen_function in place so that no rule reaches into the prologue; with lift, peephole_lift, for
 * the code the SSA path lifts. */
void gen_peephole_function(Gen *g, int enter, int lift);
/* Proves the flow of the function's current instructions and chooses its slots: the number
 * chosen, or -1 when it keeps its frame. */
int gen_stack_analyse(Gen *g, struct StackFunction *f);
/* Replaces the image from begin with the n entries of code. */
void gen_set_tail(Gen *g, int begin, const Insn *code, int n);

/* The words a call of fn pushes: a record result's pointer, then the arguments. */
int gen_arg_words(const Obj *fn);

/* codegen_ssa.c: lifts the function just generated, from its ENTER at index enter, and prints
 * its SSA form, or why it is refused, and its --ssa-report line to the diagnostic stream. On the
 * SSA path it lowers a function the lifter accepts in place and returns 1: with step 4's stack
 * allocation, or with step 2's lowering followed by the stack-locals pass (and the leaf-frame
 * omission). Otherwise the image is left as it is and it returns 0, and the caller goes on with
 * gen_stack_locals. gen_ssa_report prints the totals for --ssa-report. */
void gen_guard_normal(Gen *g, Image *candidate, const Insn *raw, int count, int marker);
int gen_guard_choose(Gen *g, Image *candidate, int enter);
int gen_ssa_function(Gen *g, int enter, int marker);
void gen_ssa_report(Gen *g);
/* Whether a local can be a stack-resident word (ADR 0034) or an SSA variable: a word without
 * volatile storage. */
int gen_is_word_local(const Obj *local);

/* codegen_value_reuse.c: holds the values the value model finds computed again, where the slots
 * for them reach the stack, and returns the number of slots chosen then. */
int gen_value_reuse(Gen *g, struct StackFunction *f, int chosen);

/* codegen_leaf.c */
void gen_omit_leaf_frame(Gen *g, int enter);

/* codegen_symbols.c */
int gen_obj_ref(Gen *g, Obj *obj);
int gen_label_ref(Gen *g, int prog_id);
int gen_helper(Gen *g, Helper h);

/* codegen_data.c */
void gen_static_objects(Gen *g);
void gen_helpers(Gen *g);

/* codegen_start.c: the code at address 0 and the routines the runtime's start file calls, or
 * the entry __cc_entry of a program object (none for a library object). */
void gen_startup(Gen *g);
void gen_entry(Gen *g);
void gen_hooks(Gen *g);
int gen_is_hook(const char *name);

/* codegen_expr.c */
void gen_expr(Gen *g, Node *n);
void gen_discard(Gen *g, Node *n);
/* Pushes the operands of a left-deep chain of kind onto the spine, leftmost first, and returns
 * the index of the first. */
int gen_flatten(Gen *g, Node *n, NodeKind kind);

/* codegen_cond.c: conditions as jumps. Each jumps to label when n is zero (false) or nonzero
 * (true), evaluating the operands of &&, || and ! left to right with short circuits. */
void gen_branch_false(Gen *g, Node *n, int label);
void gen_branch_true(Gen *g, Node *n, int label);
void gen_logical(Gen *g, Node *n);

/* codegen_ops.c */
void gen_convert(Gen *g, const Type *from, const Type *to);
void gen_binop(Gen *g, NodeKind kind, const Type *type);
void gen_rhs_op(Gen *g, Node *binary);
void gen_add_const(Gen *g, uint32_t v);

/* codegen_divide.c */
int gen_fold_divide(Gen *g, Node *n);
int gen_divide_rhs(Gen *g, NodeKind kind, const Type *type, Node *rhs);

/* codegen_lvalue.c */
void gen_addr(Gen *g, Node *n);
void gen_load(Gen *g, const Type *t);
void gen_store(Gen *g, const Type *t);
int gen_is_word(const Type *t);
int gen_frame_offset(Gen *g, const Node *n, int32_t *slot);
int gen_frame_word(Gen *g, const Node *n, int32_t *slot);
void gen_assign(Gen *g, Node *n, int want);
void gen_update(Gen *g, Node *n, int want);

/* codegen_call.c */
void gen_call(Gen *g, Node *n);
void gen_va_start(Gen *g, Node *n);
void gen_va_arg(Gen *g, Node *n);
void gen_prologue_args(Gen *g, Obj *fn);

/* codegen_inline.c */
int gen_inline_static_call(Gen *g, Node *call, const Obj *callee);

/* codegen_record.c */
void gen_copy_value(Gen *g, Node *source, const Type *t);
void gen_zero_slot(Gen *g, int32_t slot, int size);
int gen_push_record(Gen *g, Node *n);
void gen_pop_record(Gen *g, int32_t slot, int size);

/* codegen_stmt.c */
void gen_stmt(Gen *g, Node *n);
void gen_push_jump(Gen *g, const Node *target, int break_id, int continue_id);
void gen_local_init(Gen *g, Obj *obj, Init *init);
void gen_return(Gen *g, Node *value);

/* codegen_holyc.c */
void gen_native(Gen *g, Node *n);
void gen_block_transfer(Gen *g, Node *n);
void gen_scalar_access(Gen *g, Op op);
void gen_asm(Gen *g, Node *n);
void gen_toplevel_calls(Gen *g);
/* Compiler-supplied routines use these at their entry and terminal instruction. */
void gen_debug_enter(Gen *g, uint32_t bytes);
void gen_debug_exit(Gen *g, Op terminal);

/* codegen_context.c: __builtin_switch_context */
void gen_switch_context(Gen *g, Node *n);

/* codegen_switch.c */
void gen_switch(Gen *g, Node *n);
int gen_case_label(Gen *g, const Node *n);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
