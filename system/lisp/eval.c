#include "execution.h"

typedef struct LispForm {
    const char *name;
    LispFrameKind kind;
    uint32_t mode;
} LispForm;

static const LispForm forms[] = {
    {"IF", FRAME_IF, 0}, {"PROGN", FRAME_SEQUENCE, 0},
    {"LET", FRAME_LET, 0}, {"LET*", FRAME_LET, 1},
    {"MULTIPLE-VALUE-LIST", FRAME_MULTIPLE_LIST, 0},
    {"SETQ", FRAME_SETQ, 0}, {"DEFVAR", FRAME_SPECIAL, 0}, {"DEFPARAMETER", FRAME_SPECIAL, 1},
    {"DOTIMES", FRAME_LOOP, 1}, {"DOLIST", FRAME_LOOP, 0},
    {"%DOTIMES", FRAME_LOOP, 1}, {"%DOLIST", FRAME_LOOP, 0},
    {"%DOTIMES-BLOCK", FRAME_LOOP, 1}, {"%DOLIST-BLOCK", FRAME_LOOP, 0},
    {"OR", FRAME_BOOLEAN, 0}, {"AND", FRAME_BOOLEAN, 1},
    {"%OR", FRAME_BOOLEAN, 0}, {"%AND", FRAME_BOOLEAN, 1},
    {"WHEN", FRAME_WHEN, 0}, {"UNLESS", FRAME_WHEN, 1},
    {"COND", FRAME_COND, 0}, {"%COND", FRAME_COND, 0},
};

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

static bool declared_binding(LispWorld *world, LispValue op, LispValue operands)
{
    if (!(lisp_named(world, op, "LET") || lisp_named(world, op, "LET*"))) {
        return false;
    }
    LispValue discarded, form, declaration;
    return lisp_take(world, &operands, &discarded) &&
           lisp_take(world, &operands, &form) &&
           lisp_take(world, &form, &declaration) && lisp_named(world, declaration, "DECLARE");
}

static bool native_scope(LispWorld *world, LispValue op, LispValue operands)
{
    static const char *names[] = {
        "FLET", "LABELS", "BLOCK", "RETURN", "RETURN-FROM", "TAGBODY", "GO",
        "CATCH", "THROW", "UNWIND-PROTECT", "LOOP", "DOTIMES", "DOLIST",
        "%LOOP-BLOCK", "%DOTIMES-BLOCK", "%DOLIST-BLOCK"
    };
    if (world->loading_seed) {
        return false;
    }
    if (declared_binding(world, op, operands)) {
        return lisp_native_definitions(world);
    }
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (lisp_named(world, op, names[i])) {
            return lisp_native_definitions(world);
        }
    }
    return false;
}

static void eval_list(LispWorld *world, LispProcess *process, LispFrame *frame,
                      LispValue op, LispValue operands)
{
    LispValue env = frame->slots[1];
    if (native_scope(world, op, operands)) {
        lisp_native_form(world, frame, frame->slots[0]);
        return;
    }
    for (uint32_t i = 0; i < sizeof(forms) / sizeof(forms[0]); i++) {
        if (lisp_named(world, op, forms[i].name)) {
            lisp_frame_begin(world, frame, forms[i].kind, operands, env);
            frame->mode = forms[i].mode;
            return;
        }
    }
    LispValue value;
    if (lisp_named(world, op, "QUOTE") || lisp_named(world, op, "QUASIQUOTE")) {
        if (!lisp_take(world, &operands, &value) || operands != LISP_NIL) {
            lisp_error(world, "program-error: quotation takes one form");
            return;
        }
        if (lisp_named(world, op, "QUASIQUOTE")) {
            lisp_frame_begin(world, frame, FRAME_QUOTE, value, env);
            frame->mode = 1;
            return;
        }
    } else if (lisp_named(world, op, "LAMBDA")) {
        if (!world->loading_seed && lisp_native_definitions(world)) {
            lisp_native_lambda(world, frame, operands);
            return;
        }
        value = lisp_lambda(world, operands, env);
    } else if (lisp_named(world, op, "FUNCTION")) {
        LispValue target, lambda, rest = operands;
        if (!world->loading_seed && lisp_take(world, &rest, &target) &&
            rest == LISP_NIL && lisp_take(world, &target, &lambda) &&
            lisp_named(world, lambda, "LAMBDA") && lisp_native_definitions(world)) {
            lisp_native_lambda(world, frame, target);
            return;
        }
        value = eval_function(world, operands, env);
    } else if (lisp_named(world, op, "DEFUN") || lisp_named(world, op, "DEFMACRO")) {
        if (!world->loading_seed) {
            lisp_frame_begin(world, frame, FRAME_DEFINE, frame->slots[0], env);
            return;
        }
        value = lisp_define(world, operands, env, lisp_named(world, op, "DEFMACRO"));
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
