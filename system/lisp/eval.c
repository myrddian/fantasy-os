/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"

/* Symbol flags above bit 15 are reserved for the builtin cache. Bands save only LISP_SPECIAL. */
#define SYNTAX_SHIFT 8u
#define SYNTAX_MASK 255u
/* Bounds on the walk that decides whether a loop can be interpreted (stand_in_loop). */
#define LOOP_STAND_IN_NODES 512u
#define LOOP_STAND_IN_DEPTH 32u

enum LispSyntax {
    SYNTAX_CALL = 1,
    SYNTAX_QUOTE,
    SYNTAX_QUASIQUOTE,
    SYNTAX_LAMBDA,
    SYNTAX_FUNCTION,
    SYNTAX_DEFUN,
    SYNTAX_DEFMACRO,
    SYNTAX_NATIVE_ONLY,
    SYNTAX_FIRST_FRAME
};

typedef struct LispForm {
    const char *name;
    LispFrameKind kind;
    uint32_t mode;
    bool native;
} LispForm;

static const LispForm forms[] = {
    {"IF", FRAME_IF, 0, false}, {"PROGN", FRAME_SEQUENCE, 0, false},
    {"LET", FRAME_LET, 0, false}, {"LET*", FRAME_LET, 1, false},
    {"MULTIPLE-VALUE-LIST", FRAME_MULTIPLE_LIST, 0, false},
    {"SETQ", FRAME_SETQ, 0, false}, {"DEFVAR", FRAME_SPECIAL, 0, false},
    {"DEFPARAMETER", FRAME_SPECIAL, 1, false},
    {"DOTIMES", FRAME_LOOP, 1, true}, {"DOLIST", FRAME_LOOP, 0, true},
    {"%DOTIMES", FRAME_LOOP, 1, false}, {"%DOLIST", FRAME_LOOP, 0, false},
    {"%DOTIMES-BLOCK", FRAME_LOOP, 1, true}, {"%DOLIST-BLOCK", FRAME_LOOP, 0, true},
    {"OR", FRAME_BOOLEAN, 0, false}, {"AND", FRAME_BOOLEAN, 1, false},
    {"%OR", FRAME_BOOLEAN, 0, false}, {"%AND", FRAME_BOOLEAN, 1, false},
    {"WHEN", FRAME_WHEN, 0, false}, {"UNLESS", FRAME_WHEN, 1, false},
    {"COND", FRAME_COND, 0, false}, {"%COND", FRAME_COND, 0, false},
};

static uint32_t classify(LispWorld *world, LispValue op)
{
    static const char *names[] = {"QUOTE", "QUASIQUOTE", "LAMBDA", "FUNCTION", "DEFUN", "DEFMACRO"};
    static const char *native_only[] = {
        "FLET", "LABELS", "BLOCK", "RETURN", "RETURN-FROM", "TAGBODY", "GO",
        "CATCH", "THROW", "UNWIND-PROTECT", "LOOP", "%LOOP-BLOCK"
    };

    for (uint32_t i = 0; i < sizeof(forms) / sizeof(forms[0]); i++) {
        if (lisp_named(world, op, forms[i].name)) {
            return SYNTAX_FIRST_FRAME + i;
        }
    }
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (lisp_named(world, op, names[i])) {
            return SYNTAX_QUOTE + i;
        }
    }
    for (uint32_t i = 0; i < sizeof(native_only) / sizeof(native_only[0]); i++) {
        if (lisp_named(world, op, native_only[i])) {
            return SYNTAX_NATIVE_ONLY;
        }
    }
    return SYNTAX_CALL;
}

static uint32_t syntax_of(LispWorld *world, LispValue op)
{
    LispValue *symbol = lisp_object(world, op, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return SYNTAX_CALL;
    }
    uint32_t syntax = (symbol[LISP_SYM_FLAGS] >> SYNTAX_SHIFT) & SYNTAX_MASK;
    if (syntax == 0) {
        syntax = classify(world, op);
        symbol[LISP_SYM_FLAGS] |= syntax << SYNTAX_SHIFT;
    }
    return syntax;
}

bool lisp_syntax_named(LispWorld *world, LispValue name)
{
    return syntax_of(world, name) != SYNTAX_CALL;
}

static LispValue eval_function(LispWorld *world, LispValue args, LispValue environment)
{
    LispValue target;
    if (!lisp_take(world, &args, &target) || args != LISP_NIL) {
        return lisp_error(world, "program-error: FUNCTION takes one form");
    }
    LispValue op, body = target;
    if (lisp_take(world, &body, &op)) {
        if (!lisp_named(world, op, "LAMBDA")) {
            return lisp_error(world, "program-error: FUNCTION expects a name or lambda");
        }
        return lisp_lambda(world, body, environment);
    }
    return lisp_function(world, target);
}

static bool declared_binding(LispWorld *world, LispValue operands)
{
    LispValue discarded, form, declaration;
    return lisp_take(world, &operands, &discarded) &&
           lisp_take(world, &operands, &form) &&
           lisp_take(world, &form, &declaration) && lisp_named(world, declaration, "DECLARE");
}

/* Whether a symbol in a loop form needs the native compiler: syntax without an interpreter
 * frame (BLOCK, RETURN, GO, FLET, LAMBDA, FUNCTION, backquote and the rest), DECLARE, or a macro
 * that the interpreter would expand, whose expansion might contain any of them. The interpreter
 * runs its own frame forms, such as WHEN, without expanding their macro definitions. */
static bool needs_compiler(LispWorld *world, LispValue value, LispValue declare)
{
    const LispValue *symbol = lisp_object(world, value, LISP_SYMBOL);
    if (symbol == NULL) {
        return false;
    }
    uint32_t syntax = syntax_of(world, value);
    if (syntax >= SYNTAX_FIRST_FRAME) {
        return false;
    }
    return value == declare || symbol[LISP_SYM_MACRO] != LISP_UNBOUND ||
           (syntax >= SYNTAX_QUASIQUOTE && syntax <= SYNTAX_NATIVE_ONLY);
}

/* Walks every cons of a form, data included, within a node and depth budget. */
static bool plain_tree(LispWorld *world, LispValue value, LispValue declare, uint32_t depth,
                       uint32_t *nodes)
{
    for (;;) {
        const LispValue *pair = lisp_pair(world, value);
        if (pair == NULL) {
            return !needs_compiler(world, value, declare);
        }
        if (*nodes == 0 || depth == 0) {
            return false;
        }
        (*nodes)--;
        if (!plain_tree(world, pair[0], declare, depth - 1u, nodes)) {
            return false;
        }
        value = pair[1];
    }
}

/* The REPL policy (docs/research/lisp-repl-latency-2026-11-29.md): a DOTIMES or DOLIST that the
 * evaluator meets is interpreted when nothing in it needs the compiler, so a typed loop does not
 * pay for a compile. Anything else, and every DEFUN, LAMBDA and named function, is compiled. */
static bool stand_in_loop(LispWorld *world, const LispForm *form, LispValue whole)
{
    if (form->kind != FRAME_LOOP) {
        return false;
    }
    LispValue declare = lisp_intern(world, "DECLARE", 7);
    uint32_t nodes = LOOP_STAND_IN_NODES;
    return world->error == NULL && plain_tree(world, whole, declare, LOOP_STAND_IN_DEPTH, &nodes);
}

static void eval_frame(LispWorld *world, LispFrame *frame, const LispForm *form, LispValue operands)
{
    uint32_t mode = form->mode;
    if (!world->loading_seed &&
        (form->native || (form->kind == FRAME_LET && declared_binding(world, operands))) &&
        lisp_native_definitions(world)) {
        if (!stand_in_loop(world, form, frame->slots[0])) {
            lisp_native_form(world, frame, frame->slots[0]);
            return;
        }
        mode |= LISP_LOOP_STAND_IN;
    }
    lisp_frame_begin(world, frame, form->kind, operands, frame->slots[1]);
    frame->mode = mode;
}

static void eval_list(LispWorld *world, LispProcess *process, LispFrame *frame,
                      LispValue op, LispValue operands)
{
    LispValue env = frame->slots[1];
    uint32_t syntax = syntax_of(world, op);
    if (syntax >= SYNTAX_FIRST_FRAME) {
        eval_frame(world, frame, &forms[syntax - SYNTAX_FIRST_FRAME], operands);
        return;
    }
    if (syntax == SYNTAX_NATIVE_ONLY && !world->loading_seed && lisp_native_definitions(world)) {
        lisp_native_form(world, frame, frame->slots[0]);
        return;
    }

    LispValue value;
    if (syntax == SYNTAX_QUOTE || syntax == SYNTAX_QUASIQUOTE) {
        if (!lisp_take(world, &operands, &value) || operands != LISP_NIL) {
            lisp_error(world, "program-error: quotation takes one form");
            return;
        }
        if (syntax == SYNTAX_QUASIQUOTE) {
            lisp_frame_begin(world, frame, FRAME_QUOTE, value, env);
            frame->mode = 1;
            return;
        }
    } else if (syntax == SYNTAX_LAMBDA) {
        if (!world->loading_seed && lisp_native_definitions(world)) {
            lisp_native_lambda(world, frame, operands);
            return;
        }
        value = lisp_lambda(world, operands, env);
    } else if (syntax == SYNTAX_FUNCTION) {
        LispValue target, lambda, rest = operands;
        if (!world->loading_seed && lisp_take(world, &rest, &target) &&
            rest == LISP_NIL && lisp_take(world, &target, &lambda) &&
            lisp_named(world, lambda, "LAMBDA") && lisp_native_definitions(world)) {
            lisp_native_lambda(world, frame, target);
            return;
        }
        value = eval_function(world, operands, env);
    } else if (syntax == SYNTAX_DEFUN || syntax == SYNTAX_DEFMACRO) {
        if (!world->loading_seed) {
            lisp_frame_begin(world, frame, FRAME_DEFINE, frame->slots[0], env);
            return;
        }
        value = lisp_define(world, operands, env, syntax == SYNTAX_DEFMACRO);
    } else {
        lisp_frame_begin(world, frame, FRAME_CALL, operands, env);
        lisp_store(world, &frame->slots[2], op);
        return;
    }
    lisp_return_frame(world, process, value);
}

void lisp_eval_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue form = frame->slots[0];
    if (lisp_object(world, form, LISP_SYMBOL) != NULL) {
        lisp_return_frame(world, process, lisp_lookup(world, form, frame->slots[1]));
        return;
    }
    const LispValue *pair = lisp_pair(world, form);
    if (pair == NULL) {
        lisp_return_frame(world, process, form);
    } else {
        eval_list(world, process, frame, pair[0], pair[1]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
