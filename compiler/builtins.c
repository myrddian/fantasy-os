/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "parse.h"

#include "isa.h"
#include "opcode.h"

#include <string.h>

/*
 * Calls of native operations. Each compiles to its operands, left to right, then one opcode, or
 * for __builtin_switch_context to the sequence of codegen_context.c. HolyC32 supplies its
 * intrinsics through holyc_builtin. The C builtins of spec/lang/c-builtins-v1.md are reserved
 * names, so they need no new syntax and are accepted in both dialects.
 */

static const Intrinsic c_builtins[] = {
    {"__builtin_setivec", ND_NATIVE, OP_SETIVEC, 1, ty_void, {ARG_INTERRUPT, ARG_INT}, 2},
    {"__builtin_ei", ND_NATIVE, OP_EI, 0, ty_void, {ARG_INT, ARG_INT}, 2},
    {"__builtin_di", ND_NATIVE, OP_DI, 0, ty_void, {ARG_INT, ARG_INT}, 2},
    {"__builtin_waitirq", ND_NATIVE, OP_WAITIRQ, 0, ty_void, {ARG_INT, ARG_INT}, CONS32_ISA_V6},
    {"__builtin_settvec", ND_NATIVE, OP_SETTVEC, 2, ty_void, {ARG_WORD_PTR, ARG_FUNCTION}, 3},
    {"__builtin_rdctx", ND_NATIVE, OP_RDCTX, 1, ty_uint, {ARG_CONTEXT, ARG_INT}, 2},
    {"__builtin_wrctx", ND_NATIVE, OP_WRCTX, 2, ty_void,
     {ARG_CONTEXT_WRITE, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_switch_context", ND_SWITCH_CONTEXT, 8, 2, ty_void,
     {ARG_WORD_PTR, ARG_WORD_PTR}, 2},
    {"__builtin_switch_context_v5", ND_SWITCH_CONTEXT, 11, 2, ty_void,
     {ARG_WORD_PTR, ARG_WORD_PTR}, 5},
    {"__builtin_switch_context_v5_1", ND_SWITCH_CONTEXT, 16, 2, ty_void,
     {ARG_WORD_PTR, ARG_WORD_PTR}, CONS32_ISA_V6},
    {"__builtin_stackroom", ND_NATIVE, OP_STACKROOM, 0, ty_uint, {ARG_INT}, CONS32_ISA_V6},
    {"__builtin_livepair", ND_NATIVE, OP_LIVEPAIR, 3, ty_uint,
     {ARG_WORD_SRC, ARG_UINT, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_pairset", ND_NATIVE, OP_PAIRSET, 1, ty_void, {ARG_WORD_PTR, ARG_INT}, 5},
    {"__builtin_movew", ND_NATIVE, OP_MOVEW, 3, ty_uint,
     {ARG_WORD_DST, ARG_WORD_SRC, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_moveb", ND_NATIVE, OP_MOVEB, 3, ty_uint,
     {ARG_BYTE_DST, ARG_BYTE_SRC, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_fillw", ND_NATIVE, OP_FILLW, 3, ty_uint,
     {ARG_WORD_DST, ARG_UINT, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_fillb", ND_NATIVE, OP_FILLB, 3, ty_uint,
     {ARG_BYTE_DST, ARG_UINT, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_outw", ND_NATIVE, OP_OUTW, 3, ty_uint,
     {ARG_WORD_DST, ARG_RAM_WORDS, ARG_UINT}, CONS32_ISA_V6},
    {"__builtin_mover", ND_NATIVE, OP_MOVER, 1, ty_uint, {ARG_DESCRIPTOR, ARG_INT}, CONS32_ISA_V6},
    {"__builtin_fillr", ND_NATIVE, OP_FILLR, 1, ty_uint, {ARG_DESCRIPTOR, ARG_INT}, CONS32_ISA_V6},
    {"__builtin_movek", ND_NATIVE, OP_MOVEK, 1, ty_uint, {ARG_DESCRIPTOR, ARG_INT}, CONS32_ISA_V6},
    {"__builtin_mmio_read32", ND_NATIVE, OP_LOAD, 2, ty_uint,
     {ARG_WORD_SRC, ARG_WORD_PTR}, CONS32_ISA_V6},
    {"__builtin_mmio_write32", ND_NATIVE, OP_STORE, 2, ty_uint,
     {ARG_WORD_DST, ARG_UINT}, CONS32_ISA_V6},
    {NULL, ND_NATIVE, OP_HALT, 0, NULL, {ARG_INT, ARG_INT}, 2}};

static Type *pointer_arg(Parser *ps, Type *base, int is_const, int is_volatile)
{
    return type_pointer(ps->arena, type_qualify(ps->arena, base, is_const, is_volatile));
}

static Type *arg_type(Parser *ps, ArgKind kind)
{
    Type *ft;

    switch (kind) {
    case ARG_INT:
    case ARG_CONTEXT:
    case ARG_CONTEXT_WRITE: return ty_int;
    case ARG_UINT: return ty_uint;
    case ARG_WORD_PTR: return type_pointer(ps->arena, ty_uint);
    case ARG_WORD_SRC: return pointer_arg(ps, ty_uint, 1, 1);
    case ARG_WORD_DST: return pointer_arg(ps, ty_uint, 0, 1);
    case ARG_RAM_WORDS: return pointer_arg(ps, ty_uint, 1, 0);
    case ARG_BYTE_SRC: return pointer_arg(ps, ty_uchar, 1, 1);
    case ARG_BYTE_DST: return pointer_arg(ps, ty_uchar, 0, 1);
    case ARG_DESCRIPTOR: return type_pointer(ps->arena, ty_void);
    default: break;
    }
    ft = type_function(ps->arena, ty_void);
    ft->is_prototype = 1;
    return type_pointer(ps->arena, ft);
}

/* An interrupt handler argument: a handler's name, or & of one. */
static Node *handler_argument(Parser *ps, const Intrinsic *in, Node *a)
{
    const Node *v = a->kind == ND_ADDR ? a->lhs : a;

    if (sema_is_error(a)) {
        return a;
    }
    if (v->kind != ND_VAR || !v->obj->is_interrupt) {
        ps_error(ps, a->tok, "'%s' needs an interrupt handler", in->name);
        return sema_error_node(ps, a->tok);
    }
    return sema_rvalue(ps, a);
}

/* A context register code becomes a plain number node. */
static Node *context_argument(Parser *ps, const Intrinsic *in, int is_read, Node *a)
{
    int ok;
    long code;
    int isa = ps->prog->isa;

    if (sema_is_error(a)) {
        return a;
    }
    code = const_eval(a, &ok);
    if (!ok || code < 0 || !isa_context_code_valid(isa, is_read, (uint32_t)code)) {
        ps_error(ps, a->tok, "'%s' needs a context register code from %s", in->name,
                 isa_context_code_range(isa, is_read));
        return sema_error_node(ps, a->tok);
    }
    return node_num(ps->arena, (uint32_t)code, ty_int, a->tok);
}

static Node *convert_argument(Parser *ps, const Intrinsic *in, int i, Node *a)
{
    if (in->arg[i] == ARG_INTERRUPT) {
        return handler_argument(ps, in, a);
    }
    a = sema_convert_assign(ps, arg_type(ps, in->arg[i]), a, a->tok, "argument");
    if (in->arg[i] == ARG_CONTEXT || in->arg[i] == ARG_CONTEXT_WRITE) {
        return context_argument(ps, in, in->arg[i] == ARG_CONTEXT, a);
    }
    return a;
}

/* The arguments in parentheses into args, up to NATIVE_MAX_ARGS. Returns the full count. */
static int parse_arguments(Parser *ps, Node **args)
{
    int count = 0;

    ps_expect(ps, "(");
    while (!ps_at(ps, ")") && !ps->panic) {
        Node *a = parse_assign(ps);

        if (count < NATIVE_MAX_ARGS) {
            args[count] = a;
        }
        count++;
        if (!ps_accept(ps, ",")) {
            break;
        }
    }
    ps_expect(ps, ")");
    return count;
}

/* The static switch pointers and, for v5.1, the IE saved before DI. */
static Obj *switch_stash(Parser *ps, const Token *tok, int words)
{
    Obj *obj = obj_static(ps, NULL, type_array(ps->arena, ty_uint, words == 16 ? 3 : 2), tok);

    obj->is_defined = 1;
    return obj;
}

Node *native_call(Parser *ps, const Intrinsic *in, const Token *tok)
{
    Node *n = node_new(ps->arena, in->kind, tok);
    Node *args[NATIVE_MAX_ARGS];
    int count = parse_arguments(ps, args);
    int i;

    if (count != in->argc) {
        ps_error(ps, tok, "'%s' takes %d argument%s", in->name, in->argc, in->argc == 1 ? "" : "s");
        return sema_error_node(ps, tok);
    }
    if (ps->prog->isa < in->isa) {
        ps_error(ps, tok, "'%s' needs native ISA v%d", in->name, in->isa);
        return sema_error_node(ps, tok);
    }
    for (i = 0; i < count; i++) {
        args[i] = convert_argument(ps, in, i, args[i]);
        if (sema_is_error(args[i])) {
            return sema_error_node(ps, tok);
        }
    }
    n->lhs = count > 0 ? args[0] : NULL;
    n->rhs = count > 1 ? args[1] : NULL;
    n->args = count > 2 ? args[2] : NULL;
    n->value = (uint32_t)in->op;
    n->type = in->ret;
    if (in->kind == ND_SWITCH_CONTEXT) {
        n->obj = switch_stash(ps, tok, in->op);
    }
    return n;
}

Node *c_builtin(Parser *ps, const Token *tok)
{
    int i;

    if (strncmp(tok->text, "__builtin_", 10) != 0 || !ps_at(ps, "(")) {
        return NULL;
    }
    for (i = 0; c_builtins[i].name != NULL; i++) {
        if (strcmp(tok->text, c_builtins[i].name) == 0) {
            return native_call(ps, &c_builtins[i], tok);
        }
    }
    return NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
