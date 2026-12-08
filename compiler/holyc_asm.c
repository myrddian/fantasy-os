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
 * HolyC32 asm blocks (spec/lang/holyc32-v1.md#inline-native-code):
 *
 *     asm { MNEMONIC[.short | .long] [OPERAND] (';' | new line) ... }
 *
 * An operand is a number,
 * optionally negated, or &identifier naming a global object, device or function. The
 * instructions are emitted exactly as written: code generation pins them so the peephole pass
 * never rewrites or removes them.
 */

static int find_mnemonic(const Token *t)
{
    int op;

    if (t->kind != TK_IDENT) {
        return -1;
    }
    for (op = 0; op <= OP_LAST_NATIVE; op++) {
        const char *name = op_mnemonic(op);
        if (name != NULL && strcmp(t->text, name) == 0) {
            return op;
        }
    }
    return -1;
}

/* The opcodes that read an operand word (spec/isa/native-v1.md, native-v2.md). */
static int takes_operand(int op)
{
    switch (op) {
    case OP_LIT:
    case OP_JMP:
    case OP_JZ:
    case OP_CALL:
    case OP_PICK:
    case OP_XCH:
    case OP_PUT:
    case OP_ENTER:
    case OP_LDL:
    case OP_STL:
    case OP_LEAL:
    case OP_RDCTX:
    case OP_WRCTX: return 1;
    default: return 0;
    }
}

/* An instruction ends at ';', at the block's '}' or where a new line starts. */
static int at_insn_end(Parser *ps)
{
    return ps_at(ps, ";") || ps_at(ps, "}") || ps->tok->kind == TK_EOF ||
           (ps->tok->flags & TF_BOL) != 0;
}

static void skip_insn(Parser *ps)
{
    do {
        ps_advance(ps);
    } while (!at_insn_end(ps));
}

static int address_operand(Parser *ps, AsmInsn *a)
{
    const Token *id = ps_expect_ident(ps);
    Symbol *sym;

    if (id == NULL) {
        ps->panic = 0;
        return 0;
    }
    sym = scope_find(ps, id->text);
    if (sym == NULL) {
        ps_error(ps, id, "use of undeclared identifier '%s'", id->text);
        return 0;
    }
    if (sym->kind != SYM_OBJ || sym->obj->is_local) {
        ps_error(ps, id, "asm operand '&%s' must name a global object or function", id->text);
        return 0;
    }
    sym->obj->is_used = 1;
    a->ref = sym->obj;
    return 1;
}

static int parse_operand(Parser *ps, AsmInsn *a)
{
    const Token *t;
    int negate;
    int is_read = a->op == OP_RDCTX;
    int is_context = is_read || a->op == OP_WRCTX;
    int isa = ps->prog->isa;

    a->has_operand = 1;
    t = ps->tok;
    if (ps_accept(ps, "&")) {
        if (is_context) {
            ps_error(ps, t, "context code must be %s", isa_context_code_range(isa, is_read));
            return 0;
        }
        return address_operand(ps, a);
    }
    negate = ps_accept(ps, "-");
    t = ps->tok;
    if (t->kind != TK_NUMBER && t->kind != TK_CHAR) {
        ps_error(ps, t, "expected a number or &identifier after '%s'", op_mnemonic(a->op));
        return 0;
    }
    ps_advance(ps);
    a->imm = negate ? 0u - t->value : t->value;
    if (is_context && !isa_context_code_valid(isa, is_read, a->imm)) {
        ps_error(ps, t, "context code must be %s", isa_context_code_range(isa, is_read));
        return 0;
    }
    return 1;
}

/* An explicit form is pinned with the assembly instruction itself. */
static int parse_form(Parser *ps, AsmInsn *a)
{
    if (!ps_accept(ps, ".")) {
        return 1;
    }
    if (!takes_operand(a->op)) {
        ps_error(ps, ps->tok, "an instruction without an operand has no optional form");
        return 0;
    }
    if (ps_accept_keyword(ps, "short")) {
        a->native_form = NATIVE_SHORT;
    } else if (ps_accept_keyword(ps, "long")) {
        a->native_form = NATIVE_LONG;
    } else {
        ps_error(ps, ps->tok, "expected .short or .long");
        return 0;
    }
    return 1;
}

/* One instruction, or NULL after reporting an error and skipping to its end. */
static AsmInsn *parse_insn(Parser *ps)
{
    const Token *t = ps->tok;
    int op = find_mnemonic(t);
    AsmInsn *a;

    if (op < 0) {
        ps_error(ps, t, "unknown asm mnemonic '%s'", t->text);
        skip_insn(ps);
        return NULL;
    }
    ps_advance(ps);
    a = arena_alloc(ps->arena, sizeof *a);
    a->op = op;
    a->tok = t;
    if (!parse_form(ps, a)) {
        skip_insn(ps);
        return NULL;
    }
    if (takes_operand(op) && at_insn_end(ps)) {
        ps_error(ps, t, "'%s' needs an operand", t->text);
        return NULL;
    }
    if (!takes_operand(op) && !at_insn_end(ps)) {
        ps_error(ps, ps->tok, "'%s' takes no operand", t->text);
        skip_insn(ps);
        return NULL;
    }
    if (takes_operand(op) && !parse_operand(ps, a)) {
        if (!at_insn_end(ps)) {
            skip_insn(ps);
        }
        return NULL;
    }
    if (!at_insn_end(ps)) {
        ps_error(ps, ps->tok, "expected ';' or a new line after '%s'", t->text);
        skip_insn(ps);
        return NULL;
    }
    return a;
}

/* Called at 'asm' with '{' next. */
Node *holyc_asm(Parser *ps)
{
    Node *n = node_new(ps->arena, ND_ASM, ps->tok);
    AsmInsn **tail = &n->asm_insns;

    ps_advance(ps);
    ps_advance(ps);
    while (!ps_at(ps, "}") && ps->tok->kind != TK_EOF) {
        AsmInsn *a;

        if (ps_accept(ps, ";")) {
            continue;
        }
        a = parse_insn(ps);
        if (a != NULL) {
            *tail = a;
            tail = &a->next;
        }
    }
    ps_expect(ps, "}");
    return n;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
