/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_COMPILER_PARSE_H
#define CONS32_COMPILER_PARSE_H

/* Shared state of the parser and checker: parse_*.c, scope.c, sema*.c and init. */

#include "ast.h"

typedef enum SymKind { SYM_OBJ, SYM_TYPEDEF, SYM_ENUM_CONST } SymKind;

/* An ordinary identifier (C99 6.2.3) or a tag, in one scope. */
typedef struct Symbol {
    const char *name;
    SymKind kind;
    Obj *obj;      /* SYM_OBJ */
    Type *type;    /* SYM_TYPEDEF, and tags */
    uint32_t value; /* SYM_ENUM_CONST */
    struct Symbol *next;
} Symbol;

typedef struct Scope {
    struct Scope *parent;
    Symbol *idents;
    Symbol *tags;
} Scope;

/* Recursive constructs whose depth is capped, so that deep input cannot exhaust the stack (the
 * return stack on CONS-32 is 1 MB). C99 5.2.4.1 asks for 63 nested parentheses and 127
 * nested blocks; the cap is MAX_NESTING of each kind. */
typedef enum NestKind {
    NEST_EXPR,
    NEST_STMT,
    NEST_DECL,
    NEST_INIT,
    NEST_RECORD,
    NEST_KINDS
} NestKind;

#define MAX_NESTING 256

typedef enum Storage { SC_NONE, SC_TYPEDEF, SC_EXTERN, SC_STATIC, SC_AUTO, SC_REGISTER } Storage;

typedef struct DeclSpec {
    Type *type;
    Storage storage;
    InlinePolicy inline_policy;
    int is_interrupt; /* the declaration began with 'interrupt' or has __interrupt */
    const Token *interrupt_at; /* the __interrupt specifier, or NULL */
    const Token *tok;
} DeclSpec;

/*
 * Parser state for one translation unit. dialect is the unit's language: the HolyC32 hooks
 * (holyc*.c) run only when it is DIALECT_HOLYC, so C files never accept HolyC32 syntax.
 */
typedef struct Parser {
    Arena *arena;
    Program *prog;
    Unit *unit;
    Dialect dialect;
    Token *tok;
    const Token *last;  /* the token before tok */
    Scope *scope;
    Scope *file_scope;
    Symbol **externals; /* program-wide: objects and functions with external linkage */
    Obj *objects_tail;
    Obj *locals_tail;
    Obj *fn;            /* the function being defined, or NULL */
    Obj *fn_name;       /* __func__ of fn, created when first used */
    Node *breakable;    /* innermost loop or switch */
    Node *loop;         /* innermost loop */
    Node *sw;           /* innermost switch */
    int panic;          /* a syntax error was reported; quiet until the next sync point */
    int nesting[NEST_KINDS];
    int nest_reported[NEST_KINDS]; /* the cap error was given inside this outermost construct */
    int in_sizeof;      /* inside a sizeof operand, which is not a use (C99 6.9p5) */
    /* HolyC32 */
    Obj *tl_locals_tail;      /* locals_tail of unit->toplevel between top-level statements */
    Obj *tl_fn_name;          /* fn_name of unit->toplevel */
    const Token *addr_target; /* the token right after a unary '&': never an implicit call */
    Node *tl_last;            /* the last statement of unit->toplevel */
} Parser;

/* parse_util.c */
int ps_at(Parser *ps, const char *punct);
int ps_at_keyword(Parser *ps, const char *kw);
int ps_accept(Parser *ps, const char *punct);
int ps_accept_keyword(Parser *ps, const char *kw);
void ps_expect(Parser *ps, const char *punct);
const Token *ps_expect_ident(Parser *ps);
void ps_advance(Parser *ps);
int ps_is_keyword(const Token *t);
void ps_error(Parser *ps, const Token *at, const char *fmt, ...);
void ps_syntax_error(Parser *ps, const char *fmt, const char *arg);
void ps_sync(Parser *ps);
void ps_skip_balanced(Parser *ps);
void ps_skip_braces(Parser *ps);
/* Enters one level of kind. Past MAX_NESTING it reports "<kind> nested too deeply", once per
 * outermost construct of that kind, and returns 0 without entering; otherwise the caller leaves
 * with ps_unnest. */
int ps_nest(Parser *ps, NestKind kind);
void ps_unnest(Parser *ps, NestKind kind);

/* parse_skip.c: skips one whole statement, after a nesting-cap error. */
void ps_skip_statement(Parser *ps);

/* scope.c */
void scope_push(Parser *ps);
void scope_pop(Parser *ps);
Symbol *scope_find(Parser *ps, const char *name);
Symbol *scope_find_local(Parser *ps, const char *name);
Symbol *scope_add(Parser *ps, const char *name, SymKind kind);
Symbol *scope_find_tag(Parser *ps, const char *name, int local_only);
Symbol *scope_add_tag(Parser *ps, const char *name, Type *t);
Symbol *scope_find_external(Parser *ps, const char *name);
void scope_add_external(Parser *ps, Obj *obj);
Obj *obj_new(Parser *ps, const char *name, Type *t, const Token *tok);
Obj *obj_static(Parser *ps, const char *name, Type *t, const Token *tok);
Obj *obj_local(Parser *ps, const char *name, Type *t, const Token *tok);
Obj *obj_string(Parser *ps, const Token *tok);
int ps_is_typename(Parser *ps, const Token *t);

/* parse_decl.c */
void parse_inline_policy(Parser *ps, InlinePolicy *old, InlinePolicy next, const Token *at);
int parse_declspec(Parser *ps, DeclSpec *ds, int allow_storage);
int parse_qualifier(Parser *ps, int *is_const, int *is_volatile);
Type *parse_type_name(Parser *ps);
int ps_at_declaration(Parser *ps);

/* parse_declarator.c */
Type *parse_declarator(Parser *ps, Type *base, const Token **name);

/* parse_params.c */
Type *parse_params(Parser *ps, Type *ret);

/* parse_record.c */
Type *parse_record(Parser *ps, TypeKind kind);
/* Parses a constant expression into *value; reports an error and returns NULL when it is
 * not an integer constant. */
Node *parse_const_expr(Parser *ps, uint32_t *value, const char *what);

/* parse_enum.c */
Type *parse_enum(Parser *ps);

/* parse_declaration.c */
Node *parse_declaration(Parser *ps, int file_scope);
void parse_static_assert(Parser *ps);

/* parse_function.c */
void parse_function(Parser *ps, const DeclSpec *ds, const Token *name, Type *type);

/* parse_init.c */
Init *parse_initializer(Parser *ps, Type **type);

/* parse_stmt.c */
Node *parse_compound(Parser *ps, int new_scope);
Node *parse_stmt(Parser *ps);

/* parse_switch.c: each is called after its keyword with n made for it */
Node *parse_switch(Parser *ps, Node *n);
Node *parse_case(Parser *ps, Node *n);
Node *parse_default(Parser *ps, Node *n);
/* Adds case n to the current switch; returns 0 when its value is a duplicate (reported). */
int ps_add_case(Parser *ps, Node *n);

/* parse_expr.c */
Node *parse_expr(Parser *ps);
Node *parse_assign(Parser *ps);
Node *parse_conditional(Parser *ps);

/* parse_unary.c */
Node *parse_cast(Parser *ps);
Node *parse_unary(Parser *ps);

/* parse_postfix.c */
Node *parse_postfix(Parser *ps);
Node *parse_postfix_tail(Parser *ps, Node *n);

/* parse_function.c */
void ps_check_labels(Parser *ps, Obj *fn);

/* parse_postfix.c */
Node *ps_var_node(Parser *ps, Obj *obj, const Token *tok);

/* holyc.c: HolyC32 declarations. Each returns 0 or NULL, doing nothing, outside HolyC32. */
int holyc(const Parser *ps);
Type *holyc_type_name(Parser *ps);
int holyc_is_typename(Parser *ps, const Token *t);
int holyc_at_declaration(Parser *ps);
int holyc_declaration(Parser *ps, int file_scope);
void holyc_check_interrupt(Parser *ps, const Token *at, const Token *name, Type *t,
                           int file_scope);
void holyc_declared(Parser *ps, const DeclSpec *ds, const Token *name, Type *t);
void holyc_mark_interrupt(Parser *ps, Obj *fn, const Token *name, int is_interrupt);
void holyc_toplevel_statement(Parser *ps);
void holyc_finish_unit(Parser *ps);

/* c_dialect.c: HolyC32 constructs in a C file. Each returns 1 after reporting one. */
int c_leak_statement(Parser *ps, int file_scope);
int c_leak_identifier(Parser *ps, const Token *tok);
int c_leak_param(Parser *ps);
int c_leak_default_arg(Parser *ps);
int c_leak_case_range(Parser *ps);
int c_leak_empty_argument(Parser *ps, int count);

/* holyc_call.c: default arguments, calls without parentheses, intrinsics */
Param *holyc_default_param(Parser *ps, Param *p);
Node *holyc_call(Parser *ps, Node *callee, const Token *tok);
Node *holyc_identifier(Parser *ps, const Token *tok, Symbol *sym);
int holyc_all_defaults(const Type *ft);

/* holyc_parse.c: statements and case ranges */
Node *holyc_statement(Parser *ps);
Node *holyc_case_range(Parser *ps, Node *n, int lo_ok);
Node *holyc_builtin(Parser *ps, const Token *tok);

/* builtins.c: calls of native operations, the HolyC32 intrinsics and the C builtins of
 * spec/lang/c-builtins-v1.md. An argument is converted as by assignment to its kind's type. */
typedef enum ArgKind {
    ARG_INT,          /* int */
    ARG_UINT,         /* unsigned */
    ARG_WORD_PTR,     /* uint32_t * */
    ARG_WORD_SRC,     /* const volatile uint32_t * */
    ARG_WORD_DST,     /* volatile uint32_t * */
    ARG_RAM_WORDS,    /* const uint32_t * */
    ARG_BYTE_SRC,     /* const volatile uint8_t * */
    ARG_BYTE_DST,     /* volatile uint8_t * */
    ARG_DESCRIPTOR,   /* void *, a rectangle descriptor */
    ARG_FUNCTION,     /* void (*)(void) */
    ARG_INTERRUPT,    /* the name of an interrupt handler, or & of one */
    ARG_CONTEXT,      /* a readable context register code, an integer constant */
    ARG_CONTEXT_WRITE /* a writable context register code, an integer constant */
} ArgKind;

#define NATIVE_MAX_ARGS 3

typedef struct Intrinsic {
    const char *name;
    NodeKind kind; /* ND_NATIVE or ND_SWITCH_CONTEXT */
    int op;        /* ND_NATIVE: the opcode. ND_SWITCH_CONTEXT: the number of saved words. */
    int argc;
    Type *ret;
    ArgKind arg[NATIVE_MAX_ARGS];
    int isa; /* the lowest --isa that allows it */
} Intrinsic;

/* Called at the '(' after in's name at tok. */
Node *native_call(Parser *ps, const Intrinsic *in, const Token *tok);
/* An undeclared identifier that names a C builtin and is followed by '('; NULL otherwise. */
Node *c_builtin(Parser *ps, const Token *tok);

/* holyc_asm.c */
Node *holyc_asm(Parser *ps);

/* sema_conv.c */
Node *sema_error_node(Parser *ps, const Token *tok);
int sema_is_error(const Node *n);
Node *sema_rvalue(Parser *ps, Node *n);
Node *sema_cast_to(Parser *ps, Node *n, Type *to);
Node *sema_promote(Parser *ps, Node *n);
int sema_is_null_pointer(Node *n);
Node *sema_convert_assign(Parser *ps, Type *to, Node *rhs, const Token *tok, const char *what);
Node *sema_explicit_cast(Parser *ps, Type *to, Node *n, const Token *tok);
Node *sema_condition(Parser *ps, Node *n, const char *what);

/* sema_arith.c */
Node *sema_binary(Parser *ps, NodeKind kind, Node *lhs, Node *rhs, const Token *tok);
Node *sema_unary(Parser *ps, NodeKind kind, Node *operand, const Token *tok);

/* sema_expr.c */
Node *sema_assign(Parser *ps, Node *lhs, Node *rhs, const Token *tok);
Node *sema_assign_op(Parser *ps, NodeKind kind, NodeKind binop, Node *lhs, Node *rhs,
                     const Token *tok);
Node *sema_conditional(Parser *ps, Node *c, Node *a, Node *b, const Token *tok);
Node *sema_comma(Parser *ps, Node *lhs, Node *rhs, const Token *tok);
int sema_check_modifiable(Parser *ps, Node *n, const Token *tok, const char *what);

/* sema_access.c */
Node *sema_addr(Parser *ps, Node *n, const Token *tok);
Node *sema_deref(Parser *ps, Node *n, const Token *tok);
Node *sema_member(Parser *ps, Node *n, const Token *op, const Token *name, int arrow);
Node *sema_subscript(Parser *ps, Node *a, Node *b, const Token *tok);
Node *sema_sizeof(Parser *ps, Type *t, const Token *tok);

/* sema_call.c */
Node *sema_call(Parser *ps, Node *callee, Node *args, int count, const Token *tok);

/* sema_decl.c */
Obj *sema_declare_global(Parser *ps, const Token *name, Type *t, Storage sc, int is_block);
void sema_define(Parser *ps, Obj *obj, const Token *name);
void sema_check_static_init(Parser *ps, Init *init);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
