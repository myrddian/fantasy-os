#include "gen.h"

/* Expression values. Left-deep chains of binary operators, &&, || and commas are walked with
 * an explicit spine, so a chain of any length costs no host recursion. */

static int is_plain_binary(NodeKind k)
{
    return k >= ND_ADD && k <= ND_GE;
}

static void gen_chain(Gen *g, Node *n)
{
    int base = g->spine_len;
    Node *cur = n;
    int i;

    while (is_plain_binary(cur->kind) && !gen_fold_divide(g, cur)) {
        gen_spine_push(g, cur);
        cur = cur->lhs;
    }
    if (!is_plain_binary(cur->kind)) {
        gen_expr(g, cur);
    }
    for (i = g->spine_len - 1; i >= base; i--) {
        gen_rhs_op(g, g->spine[i]);
    }
    g->spine_len = base;
}

/* Pushes the operands of a left-deep chain of kind onto the spine, leftmost first, and returns
 * the index of the first. */
static int flatten(Gen *g, Node *n, NodeKind kind)
{
    int base = g->spine_len;
    Node *cur = n;
    int lo;
    int hi;

    while (cur->kind == kind) {
        gen_spine_push(g, cur->rhs);
        cur = cur->lhs;
    }
    gen_spine_push(g, cur);
    for (lo = base, hi = g->spine_len - 1; lo < hi; lo++, hi--) {
        Node *t = g->spine[lo];

        g->spine[lo] = g->spine[hi];
        g->spine[hi] = t;
    }
    return base;
}

/* Jumps to label when n is zero. An && chain jumps at its first zero operand. */
void gen_branch_false(Gen *g, Node *n, int label)
{
    int base;
    int i;

    if (n->kind != ND_LOGAND) {
        gen_expr(g, n);
        gen_jump(g, OP_JZ, label);
        return;
    }
    base = flatten(g, n, ND_LOGAND);
    for (i = base; i < g->spine_len; i++) {
        gen_branch_false(g, g->spine[i], label);
    }
    g->spine_len = base;
}

static void gen_logical(Gen *g, Node *n)
{
    int no = gen_new_label(g);
    int yes = gen_new_label(g);
    int end = gen_new_label(g);
    int base = flatten(g, n, n->kind);
    int i;

    for (i = base; i < g->spine_len; i++) {
        gen_expr(g, g->spine[i]);
        if (n->kind == ND_LOGAND || i == g->spine_len - 1) {
            gen_jump(g, OP_JZ, no);
        } else {
            int next = gen_new_label(g);

            gen_jump(g, OP_JZ, next);
            gen_jump(g, OP_JMP, yes);
            gen_label(g, next);
        }
    }
    g->spine_len = base;
    gen_label(g, yes);
    gen_imm(g, OP_LIT, 1);
    gen_jump(g, OP_JMP, end);
    gen_label(g, no);
    gen_imm(g, OP_LIT, 0);
    gen_label(g, end);
}

/* Keep the tested word on the stack for the matching negation or identity arm. */
static int gen_absolute_cond(Gen *g, const Node *n)
{
    const Node *test = n->cond;
    const Node *value = n->els;
    int32_t slot;
    int end;

    if (test->kind != ND_LT || test->lhs->kind != ND_VAR || test->lhs->type->is_unsigned ||
        test->rhs->kind != ND_NUM || test->rhs->value != 0 || value->kind != ND_VAR ||
        n->then->kind != ND_NEG || n->then->lhs->kind != ND_VAR ||
        test->lhs->obj != value->obj || n->then->lhs->obj != value->obj ||
        !gen_frame_word(g, value, &slot)) {
        return 0;
    }
    end = gen_new_label(g);
    gen_imm(g, OP_LDL, (uint32_t)slot);
    gen_op(g, OP_DUP);
    gen_imm(g, OP_LIT, 0);
    gen_op(g, OP_LT);
    gen_jump(g, OP_JZ, end);
    gen_op(g, OP_NEG);
    gen_label(g, end);
    return 1;
}

/* cond ? then : els, as a value (want) or for effect only. */
static void gen_cond(Gen *g, Node *n, int want)
{
    int els;
    int end;

    if (want && gen_absolute_cond(g, n)) {
        return;
    }
    els = gen_new_label(g);
    end = gen_new_label(g);
    gen_branch_false(g, n->cond, els);
    if (want) {
        gen_expr(g, n->then);
    } else {
        gen_discard(g, n->then);
    }
    gen_jump(g, OP_JMP, end);
    gen_label(g, els);
    if (want) {
        gen_expr(g, n->els);
    } else {
        gen_discard(g, n->els);
    }
    gen_label(g, end);
}

static void gen_comma(Gen *g, Node *n, int want)
{
    int base = flatten(g, n, ND_COMMA);
    int last = g->spine_len - 1;
    int i;

    for (i = base; i < last; i++) {
        gen_discard(g, g->spine[i]);
    }
    if (want) {
        gen_expr(g, g->spine[last]);
    } else {
        gen_discard(g, g->spine[last]);
    }
    g->spine_len = base;
}

static void gen_value_of_lvalue(Gen *g, Node *n)
{
    int32_t slot;

    if (type_is_record(n->type)) {
        gen_addr(g, n);
    } else if (gen_frame_word(g, n, &slot)) {
        gen_imm(g, OP_LDL, (uint32_t)slot);
    } else {
        gen_addr(g, n);
        gen_load(g, n->type);
    }
}

static void gen_unary(Gen *g, Node *n)
{
    gen_expr(g, n->lhs);
    if (n->kind == ND_NEG) {
        gen_op(g, OP_NEG);
    } else if (n->kind == ND_BITNOT) {
        gen_op(g, OP_NOT);
    } else {
        gen_imm(g, OP_LIT, 0);
        gen_op(g, OP_EQ);
    }
}

void gen_expr(Gen *g, Node *n)
{
    if (n->type != NULL && n->type->kind == TY_VOID) {
        gen_discard(g, n);
        return;
    }
    switch (n->kind) {
    case ND_NUM: gen_imm(g, OP_LIT, n->value); return;
    case ND_VAR:
    case ND_DEREF:
    case ND_MEMBER:
    case ND_COMPOUND_LIT: gen_value_of_lvalue(g, n); return;
    case ND_CAST:
        gen_expr(g, n->lhs);
        gen_convert(g, n->lhs->type, n->type);
        return;
    case ND_ADDR: gen_addr(g, n->lhs); return;
    case ND_CALL: gen_call(g, n); return;
    case ND_NEG:
    case ND_BITNOT:
    case ND_NOT: gen_unary(g, n); return;
    case ND_LOGAND:
    case ND_LOGOR: gen_logical(g, n); return;
    case ND_COND: gen_cond(g, n, 1); return;
    case ND_COMMA: gen_comma(g, n, 1); return;
    case ND_ASSIGN: gen_assign(g, n, 1); return;
    case ND_ASSIGN_OP:
    case ND_POST_OP: gen_update(g, n, 1); return;
    case ND_VA_ARG: gen_va_arg(g, n); return;
    case ND_NATIVE: gen_native(g, n); return;
    case ND_SWITCH_CONTEXT: gen_switch_context(g, n); return;
    default: break;
    }
    if (is_plain_binary(n->kind)) {
        gen_chain(g, n);
        return;
    }
    gen_internal_error(n, "this expression");
}

/* Evaluates n for its side effects only. Only a volatile scalar lvalue is read. */
void gen_discard(Gen *g, Node *n)
{
    switch (n->kind) {
    case ND_NUM: return;
    case ND_ASSIGN: gen_assign(g, n, 0); return;
    case ND_ASSIGN_OP:
    case ND_POST_OP: gen_update(g, n, 0); return;
    case ND_COMMA: gen_comma(g, n, 0); return;
    case ND_CAST: gen_discard(g, n->lhs); return;
    case ND_COND: gen_cond(g, n, 0); return;
    case ND_VA_START: gen_va_start(g, n); return;
    case ND_SWITCH_CONTEXT: gen_switch_context(g, n); return;
    case ND_NATIVE:
    case ND_CALL:
        if (n->kind == ND_NATIVE) {
            gen_native(g, n);
        } else {
            gen_call(g, n);
        }
        if (n->type->kind != TY_VOID) {
            gen_op(g, OP_DROP);
        }
        return;
    case ND_VAR:
    case ND_DEREF:
    case ND_MEMBER:
    case ND_COMPOUND_LIT:
        if (n->kind == ND_VAR && !n->type->is_volatile) {
            return;
        }
        gen_addr(g, n);
        if (type_is_scalar(n->type) && n->type->is_volatile) {
            gen_load(g, n->type);
        }
        gen_op(g, OP_DROP);
        return;
    default: break;
    }
    if (n->type == NULL || n->type->kind == TY_VOID) {
        gen_internal_error(n, "this void expression");
        return;
    }
    gen_expr(g, n);
    gen_op(g, OP_DROP);
}
