#include "parse.h"

/* Function calls (C99 6.5.2.2). Arguments matching prototype parameters are converted as if
 * by assignment; the others get the default argument promotions. */

static int check_count(Parser *ps, const Type *ft, int count, const Token *tok)
{
    int want = ft->param_count;

    if (!ft->is_prototype || count == want || (ft->is_variadic && count > want)) {
        return 1;
    }
    ps_error(ps, tok, ft->is_variadic ? "expected at least %d argument%s, got %d"
                                      : "expected %d argument%s, got %d",
             want, want == 1 ? "" : "s", count);
    return 0;
}

/* Converts each argument in place and relinks the list. Returns 0 when one is in error. */
static int convert_args(Parser *ps, const Type *ft, Node **args)
{
    Node **link = args;
    Param *p = ft->is_prototype ? ft->params : NULL;
    int ok = 1;

    while (*link != NULL) {
        Node *arg = *link;
        Node *next = arg->next;

        if (p != NULL) {
            arg = sema_convert_assign(ps, p->type, arg, arg->tok, "argument");
            p = p->next;
        } else {
            arg = sema_promote(ps, arg);
        }
        if (sema_is_error(arg)) {
            ok = 0;
        }
        arg->next = next;
        *link = arg;
        link = &arg->next;
    }
    return ok;
}

Node *sema_call(Parser *ps, Node *callee, Node *args, int count, const Token *tok)
{
    Type *ft;
    Type *ret;
    Node *n;

    callee = sema_rvalue(ps, callee);
    if (sema_is_error(callee)) {
        return callee;
    }
    if (callee->type->kind != TY_PTR || callee->type->base->kind != TY_FUNC) {
        ps_error(ps, tok, "called object is not a function or function pointer");
        return sema_error_node(ps, tok);
    }
    ft = callee->type->base;
    if (!check_count(ps, ft, count, tok) || !convert_args(ps, ft, &args)) {
        return sema_error_node(ps, tok);
    }
    ret = type_unqualified(ft->base);
    if (ret->kind != TY_VOID && !type_is_complete(ret)) {
        ps_error(ps, tok, "calling a function with an incomplete return type");
        return sema_error_node(ps, tok);
    }
    n = node_new(ps->arena, ND_CALL, tok);
    n->type = ret;
    n->lhs = callee;
    n->args = args;
    n->arg_count = count;
    n->func_type = ft;
    if (type_is_record(ret) && ps->fn != NULL) {
        n->obj = obj_local(ps, NULL, ret, tok);
    }
    return n;
}
