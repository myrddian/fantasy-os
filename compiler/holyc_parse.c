#include "parse.h"

#include "opcode.h"

#include <string.h>

/*
 * HolyC32 statements and expressions (spec/lang/holyc32-v1.md): the bare string print
 * statement, case ranges and the intrinsics Fix, Unfix, Tag, Cons, Car, Cdr and
 * SetInterruptHandler.
 */

#define MAX_CASE_RANGE 4096u

/* Print, declared at file scope as the runtime declares it when the unit has not. */
static Obj *print_function(Parser *ps, const Token *at)
{
    Symbol *sym = scope_find(ps, "Print");
    Scope *saved = ps->scope;
    Token *name;
    Param *fmt;
    Type *ft;
    Obj *obj;

    if (sym != NULL && sym->kind == SYM_OBJ && sym->obj->is_function) {
        return sym->obj;
    }
    name = arena_alloc(ps->arena, sizeof *name);
    *name = *at;
    name->kind = TK_IDENT;
    name->text = "Print";
    name->len = 5;
    fmt = arena_alloc(ps->arena, sizeof *fmt);
    fmt->name = "fmt";
    fmt->type = type_pointer(ps->arena, type_qualify(ps->arena, ty_char, 1, 0));
    fmt->tok = at;
    ft = type_function(ps->arena, ty_int);
    ft->is_prototype = 1;
    ft->is_variadic = 1;
    ft->params = fmt;
    ft->param_count = 1;
    ps->scope = ps->file_scope;
    obj = sema_declare_global(ps, name, ft, SC_EXTERN, 0);
    ps->scope = saved;
    return obj;
}

/* "fmt", args; is Print("fmt", args); */
static Node *print_statement(Parser *ps)
{
    const Token *tok = ps->tok;
    Node *n = node_new(ps->arena, ND_EXPR_STMT, tok);
    Node *callee = ps_var_node(ps, print_function(ps, tok), tok);
    Node head;
    Node *tail = &head;
    int count = 0;

    head.next = NULL;
    do {
        tail->next = parse_assign(ps);
        tail = tail->next;
        count++;
    } while (!ps->panic && ps_accept(ps, ","));
    ps_expect(ps, ";");
    n->lhs = sema_rvalue(ps, sema_call(ps, callee, head.next, count, tok));
    return n;
}

/* The HolyC32 statement forms, or NULL when the statement is a C one. */
Node *holyc_statement(Parser *ps)
{
    if (!holyc(ps)) {
        return NULL;
    }
    if (ps->tok->kind == TK_STRING) {
        return print_statement(ps);
    }
    if (ps_at_keyword(ps, "asm") && token_is(ps->tok->next, "{")) {
        return holyc_asm(ps);
    }
    return NULL;
}

static int range_is_empty(uint32_t lo, uint32_t hi, int is_unsigned)
{
    return is_unsigned ? hi < lo : (int32_t)hi < (int32_t)lo;
}

/* case LO ... HI: with n holding LO (lo_ok when it was a constant), at the '...'. The range
 * becomes one case per value, each the body of the one before, as `case LO: case LO+1: ...`
 * would be. Returns the last, which takes the statement. */
Node *holyc_case_range(Parser *ps, Node *n, int lo_ok)
{
    int is_unsigned = ps->sw != NULL && ps->sw->cond->type->is_unsigned;
    uint32_t lo = n->value;
    uint32_t hi = 0;
    Node *last = n;
    uint32_t k;

    ps_advance(ps);
    if (parse_const_expr(ps, &hi, "case range end") == NULL || !lo_ok) {
        return n;
    }
    if (range_is_empty(lo, hi, is_unsigned) && is_unsigned) {
        ps_error(ps, n->tok, "empty case range %u ... %u", (unsigned)lo, (unsigned)hi);
        return n;
    }
    if (range_is_empty(lo, hi, is_unsigned)) {
        ps_error(ps, n->tok, "empty case range %d ... %d", (int)(int32_t)lo, (int)(int32_t)hi);
        return n;
    }
    if (hi - lo >= MAX_CASE_RANGE) {
        ps_error(ps, n->tok, "case range has more than %d values", (int)MAX_CASE_RANGE);
        return n;
    }
    if (!ps_add_case(ps, n)) {
        return n;
    }
    for (k = 1; k <= hi - lo; k++) {
        Node *c = node_new(ps->arena, ND_CASE, n->tok);

        c->value = lo + k;
        last->body = c;
        last = c;
        if (!ps_add_case(ps, c)) {
            break;
        }
    }
    return last;
}

typedef struct Intrinsic {
    const char *name;
    Op op;
    int argc;
    Type *ret;
    Type *arg;
} Intrinsic;

static const Intrinsic intrinsics[] = {
    {"Fix", OP_FIX, 1, ty_uint, ty_int},   {"Unfix", OP_UNFIX, 1, ty_int, ty_uint},
    {"Tag", OP_TAG, 1, ty_uint, ty_uint},  {"Cons", OP_CONS, 2, ty_uint, ty_uint},
    {"Car", OP_CAR, 1, ty_uint, ty_uint},  {"Cdr", OP_CDR, 1, ty_uint, ty_uint},
    {"SetInterruptHandler", OP_SETIVEC, 1, ty_void, NULL},
    {NULL, OP_HALT, 0, NULL, NULL}};

/* The handler argument: an interrupt handler's name, or & of one. */
static Node *handler_argument(Parser *ps, Node *a)
{
    const Node *v = a->kind == ND_ADDR ? a->lhs : a;

    if (sema_is_error(a)) {
        return a;
    }
    if (v->kind != ND_VAR || !v->obj->is_interrupt) {
        ps_error(ps, a->tok, "'SetInterruptHandler' needs an interrupt handler");
        return sema_error_node(ps, a->tok);
    }
    return sema_rvalue(ps, a);
}

static Node *intrinsic_call(Parser *ps, const Intrinsic *in, const Token *tok)
{
    Node *n = node_new(ps->arena, ND_NATIVE, tok);
    Node *args[2];
    int count = 0;

    ps_expect(ps, "(");
    while (!ps_at(ps, ")") && !ps->panic) {
        Node *a = parse_assign(ps);

        if (count < 2) {
            args[count] = a;
        }
        count++;
        if (!ps_accept(ps, ",")) {
            break;
        }
    }
    ps_expect(ps, ")");
    if (count != in->argc) {
        ps_error(ps, tok, "'%s' takes %d argument%s", in->name, in->argc, in->argc == 1 ? "" : "s");
        return sema_error_node(ps, tok);
    }
    if (in->arg == NULL) {
        n->lhs = handler_argument(ps, args[0]);
    } else {
        n->lhs = sema_convert_assign(ps, in->arg, args[0], args[0]->tok, "argument");
        n->rhs = count > 1 ? sema_convert_assign(ps, in->arg, args[1], args[1]->tok, "argument")
                           : NULL;
    }
    if (sema_is_error(n->lhs) || (n->rhs != NULL && sema_is_error(n->rhs))) {
        return sema_error_node(ps, tok);
    }
    n->value = (uint32_t)in->op;
    n->type = in->ret;
    return n;
}

/* An undeclared identifier that names an intrinsic; NULL for any other. */
Node *holyc_builtin(Parser *ps, const Token *tok)
{
    int i;

    for (i = 0; intrinsics[i].name != NULL; i++) {
        if (strcmp(tok->text, intrinsics[i].name) == 0 && ps_at(ps, "(")) {
            return intrinsic_call(ps, &intrinsics[i], tok);
        }
    }
    return NULL;
}
