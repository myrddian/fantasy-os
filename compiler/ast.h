/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_AST_H
#define CONS32_COMPILER_AST_H

#include "type.h"

#include <stdint.h>

/*
 * The typed syntax tree that the parser builds and code generation consumes.
 *
 * Every expression node has a type. Conversions are explicit: the checker inserts ND_CAST for
 * integer promotions, the usual arithmetic conversions and conversion as if by assignment, and
 * ND_ADDR for array-to-pointer and function-to-pointer decay. Pointer arithmetic is scaled in
 * the tree: p + i is ND_ADD(p, ND_MUL(i, size)) with the pointer on the left, and p - q is
 * ND_DIV(ND_SUB(p, q), size). Loads are implicit: an lvalue (ND_VAR, ND_DEREF, ND_MEMBER,
 * ND_COMPOUND_LIT) used for its value is read with its own type, and the operands of a
 * binary operator always have the same type unless the kind says otherwise.
 */

typedef struct Node Node;
typedef struct Obj Obj;

typedef enum NodeKind {
    ND_NUM,          /* value: a 32-bit constant of type */
    ND_VAR,          /* obj: an object or function designator */
    ND_CAST,         /* lhs converted to type (integer, pointer or void) */
    ND_ADDR,         /* the address of lvalue lhs, also used for decay */
    ND_DEREF,        /* the object lhs points to */
    ND_MEMBER,       /* member of the struct or union lhs */
    ND_CALL,         /* lhs (a function pointer) called with args */
    ND_NEG,          /* -lhs */
    ND_BITNOT,       /* ~lhs */
    ND_NOT,          /* !lhs, an int; lhs is any scalar */
    ND_ADD,          /* lhs + rhs; for pointers lhs is the pointer and rhs is scaled */
    ND_SUB,          /* lhs - rhs; pointer - integer as for ND_ADD, pointer - pointer as int */
    ND_MUL,
    ND_DIV,          /* signed or unsigned by type */
    ND_MOD,
    ND_SHL,          /* rhs has its own promoted type */
    ND_SHR,          /* arithmetic when type is signed */
    ND_BITAND,
    ND_BITOR,
    ND_BITXOR,
    ND_EQ,           /* comparisons are int; lhs->type says signed or unsigned */
    ND_NE,
    ND_LT,
    ND_LE,
    ND_GT,
    ND_GE,
    ND_LOGAND,       /* int; operands are any scalars, tested against zero */
    ND_LOGOR,
    ND_COND,         /* cond ? then : els; then and els are converted to type */
    ND_COMMA,        /* lhs, then rhs */
    ND_ASSIGN,       /* lhs = rhs, rhs converted to lhs->type; structs are copied */
    ND_ASSIGN_OP,    /* lhs binop= rhs, yielding the new value (also ++x and --x) */
    ND_POST_OP,      /* x++ and x--: lhs binop= rhs, yielding the old value */
    ND_COMPOUND_LIT, /* obj initialised by init, then used as an lvalue */
    ND_VA_START,     /* va_start(lhs, ...): lhs is the va_list lvalue */
    ND_VA_ARG,       /* va_arg(lhs, type) */
    ND_NATIVE,       /* value is an Op applied to lhs, rhs and args when set; for
                        RDCTX lhs is the ND_NUM operand word instead */
    ND_SWITCH_CONTEXT, /* context switch: obj stashes pointers and value selects the variant */
    /* statements */
    ND_BLOCK,        /* body: statements linked by next */
    ND_EXPR_STMT,    /* lhs evaluated and discarded */
    ND_DECL,         /* obj, an automatic object, comes into scope; init when it has one */
    ND_IF,           /* cond, then, els (els may be NULL) */
    ND_WHILE,        /* cond, body */
    ND_DO,           /* body, cond */
    ND_FOR,          /* init (a statement or NULL), cond, inc (may be NULL), body */
    ND_SWITCH,       /* cond (promoted), body, cases, default_case */
    ND_CASE,         /* value converted to the switch type; body; case_next */
    ND_DEFAULT,      /* body */
    ND_BREAK,        /* target: the loop or switch */
    ND_CONTINUE,     /* target: the loop */
    ND_RETURN,       /* lhs converted to the return type, or NULL */
    ND_GOTO,         /* label */
    ND_LABEL,        /* label, body */
    ND_ASM           /* HolyC32 asm block: asm_insns, emitted as written */
} NodeKind;

/* One instruction of a HolyC32 asm block: op is an Op of emit.h. With ref set the operand is
 * ref's address, otherwise imm when has_operand. */
typedef struct AsmInsn {
    int op;
    int has_operand;
    int native_form;
    uint32_t imm;
    struct Obj *ref;
    const Token *tok;
    struct AsmInsn *next;
} AsmInsn;

/* One store of an initializer: expr, converted to type, goes to offset bytes into the object.
 * A string initializing a char array has bytes and len instead of expr (len counts the bytes
 * copied, at most the array size). type may be a struct or union when one is copied whole. */
typedef struct InitItem {
    int offset;
    Type *type;
    Node *expr;
    const char *bytes;
    int len;
    struct InitItem *next;
} InitItem;

/* An initializer: zero_fill clears the whole object first (every brace-enclosed or string
 * initializer), then the items are stored in order, so a later item for the same place wins. */
typedef struct Init {
    InitItem *items;
    int zero_fill;
} Init;

typedef struct Label {
    const char *name;
    const Token *tok;
    int defined;
    int id;
    struct Label *next;
} Label;

typedef enum InlinePolicy {
    INLINE_NONE, INLINE_HINT, INLINE_ALWAYS, INLINE_NEVER
} InlinePolicy;

typedef enum Linkage { LINK_NONE, LINK_INTERNAL, LINK_EXTERNAL } Linkage;

/*
 * A named or anonymous object or function. Objects with static storage (file scope, block-scope
 * static, string literals and file-scope compound literals) are on Program.objects; automatic
 * objects (parameters, locals, block compound literals, hidden call buffers) are on their
 * function's locals list.
 */
struct Obj {
    const char *name;
    const Token *tok;
    Type *type;
    int id;          /* unique in the program, for labels of internal and anonymous objects */
    Linkage linkage;
    InlinePolicy inline_policy;
    int is_function;
    int is_local;    /* automatic storage duration */
    int is_param;
    int is_defined;  /* function with a body, or object with storage in this program */
    int has_init;    /* an object defined by an initializer */
    int is_string;   /* an anonymous string literal array */
    int is_used;     /* referenced by an expression */
    int is_interrupt; /* HolyC32 interrupt handler: returns with IRET */
    int interrupt_decl; /* HolyC32 declarations seen: 1 with 'interrupt', -1 without, 0 none */
    int is_device;   /* HolyC32 device: an object at device_addr, never emitted */
    uint32_t device_addr;
    Init init;       /* static objects: their initializer; all zero without one */
    /* functions */
    Obj *params;     /* parameter objects in order, linked by next_param */
    Obj *locals;     /* every automatic object, linked by next */
    Node *body;
    const Token *def_tok; /* the name token of the definition */
    int def_runtime;      /* the definition is in one of the runtime's sources */
    Label *labels;
    Obj *next;
    Obj *next_param;
};

struct Node {
    NodeKind kind;
    const Token *tok; /* source position */
    Type *type;       /* expressions: the result type; NULL for statements */
    Node *lhs;
    Node *rhs;
    uint32_t value;   /* ND_NUM, ND_CASE; ND_CALL: raw PC + 2 during inline scan, then 1 if selected */
    Obj *obj;         /* ND_VAR, ND_DECL, ND_COMPOUND_LIT; ND_CALL: struct result buffer;
                         ND_SWITCH_CONTEXT: its two-word static stash */
    Member *member;   /* ND_MEMBER */
    NodeKind binop;   /* ND_ASSIGN_OP, ND_POST_OP: ND_ADD, ND_SUB, ... ND_SHR */
    Type *op_type;    /* ND_ASSIGN_OP, ND_POST_OP: the type the operation is done in */
    Node *args;       /* ND_CALL: linked arguments; ND_NATIVE: third operand */
    int arg_count;
    Type *func_type;  /* ND_CALL: the callee's function type */
    Init *init;       /* ND_DECL (NULL without an initializer), ND_COMPOUND_LIT */
    Node *cond;
    Node *then;
    Node *els;
    Node *for_init;
    Node *inc;
    Node *body;
    Node *cases;        /* ND_SWITCH: its ND_CASE nodes linked by case_next */
    Node *default_case; /* ND_SWITCH */
    Node *case_next;
    Node *target;     /* ND_BREAK, ND_CONTINUE */
    Label *label;     /* ND_GOTO, ND_LABEL */
    AsmInsn *asm_insns; /* ND_ASM */
    Node *next;
};

/* One input file. toplevel is the routine holding a HolyC32 file's top-level statements, in
 * order, or NULL when the file has none. */
typedef struct Unit {
    const char *path;
    Dialect dialect;
    int is_runtime; /* one of the runtime's sources */
    Obj *toplevel;
} Unit;

/* A call whose callee is a named function, recorded for whole-program checks. */
typedef struct CallSite {
    Node *call;
    Obj *callee;
    Obj *caller;
    struct CallSite *next_in_fn; /* scratch adjacency list for inlining */
    int inline_score;
    const Token *at; /* the callee's name */
    struct CallSite *next;
} CallSite;

typedef struct Program {
    Obj *objects; /* every static object and function, in order of first declaration */
    CallSite *direct_calls; /* every call of a named function, in every unit */
    Unit *units;
    int unit_count;
    int next_id;
    int isa; /* --isa= C32N version and profile */
} Program;

/* ast.c */
Node *node_new(Arena *a, NodeKind kind, const Token *tok);
Node *node_num(Arena *a, uint32_t value, Type *type, const Token *tok);
int node_is_lvalue(const Node *n);

/* parse_program.c */
/* isa is the native ISA version the program targets: v3-only operations need 3. */
Program *parse_program(TokenList **files, int count, int isa);

/* sema.c */
int sema_check(Program *p);

/* const_eval.c: values are 32-bit patterns returned sign-extended, so (uint32_t) recovers them. */
long const_eval(Node *n, int *ok);
uint32_t const_eval_codegen(Node *n, int *ok);
/* An arithmetic or address constant: *sym is NULL for a plain integer. */
int const_eval_reloc(Node *n, Obj **sym, long *offset);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
