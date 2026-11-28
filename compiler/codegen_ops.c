#include "gen.h"

/* Conversions between scalar types and the arithmetic and comparison operators. */

void gen_add_const(Gen *g, uint32_t v)
{
    if (v != 0) {
        gen_imm(g, OP_LIT, v);
        gen_op(g, OP_ADD);
    }
}

static void gen_narrow(Gen *g, const Type *to)
{
    uint32_t bits = (uint32_t)to->size * 8u;

    if (to->is_unsigned) {
        gen_imm(g, OP_LIT, (1u << bits) - 1u);
        gen_op(g, OP_AND);
        return;
    }
    gen_imm(g, OP_LIT, 32u - bits);
    gen_op(g, OP_SHL);
    gen_imm(g, OP_LIT, 32u - bits);
    gen_op(g, OP_SAR);
}

/* Converts the canonical word on top from one scalar type to another (C99 6.3.1). */
void gen_convert(Gen *g, const Type *from, const Type *to)
{
    int from_unsigned = from->is_unsigned || from->kind == TY_BOOL;

    if (to->kind == TY_VOID) {
        if (from->kind != TY_VOID) {
            gen_op(g, OP_DROP);
        }
        return;
    }
    if (to->kind == TY_BOOL) {
        if (from->kind != TY_BOOL) {
            gen_imm(g, OP_LIT, 0);
            gen_op(g, OP_EQ);
            gen_imm(g, OP_LIT, 0);
            gen_op(g, OP_EQ);
        }
        return;
    }
    if (to->size >= 4 || (from->size < to->size && (from_unsigned || !to->is_unsigned)) ||
        (from->size == to->size && from_unsigned == to->is_unsigned)) {
        return;
    }
    gen_narrow(g, to);
}

static void gen_compare(Gen *g, NodeKind kind, int is_unsigned)
{
    switch (kind) {
    case ND_EQ: gen_op(g, OP_EQ); return;
    case ND_NE:
        gen_op(g, OP_EQ);
        gen_imm(g, OP_LIT, 0);
        gen_op(g, OP_EQ);
        return;
    case ND_LT: gen_op(g, is_unsigned ? OP_ULT : OP_LT); return;
    case ND_GT:
        if (is_unsigned) {
            gen_op(g, OP_SWAP);
        }
        gen_op(g, is_unsigned ? OP_ULT : OP_GT);
        return;
    case ND_LE:
    case ND_GE:
        if (!is_unsigned) {
            if (kind == ND_GE) {
                gen_op(g, OP_SWAP);
            }
            gen_op(g, OP_LE);
            return;
        }
        if (kind == ND_LE) {
            gen_op(g, OP_SWAP);
        }
        gen_op(g, OP_ULT);
        gen_imm(g, OP_LIT, 1);
        gen_op(g, OP_XOR);
        return;
    default: return;
    }
}

/* lhs rhs -> result, for the arithmetic and comparison kinds. For a comparison, type is the
 * operands' type; otherwise it is the result type. */
void gen_binop(Gen *g, NodeKind kind, const Type *type)
{
    int u = type->is_unsigned;

    switch (kind) {
    case ND_ADD: gen_op(g, OP_ADD); return;
    case ND_SUB: gen_op(g, OP_SUB); return;
    case ND_MUL: gen_op(g, OP_MUL); return;
    case ND_DIV: gen_op(g, u ? OP_DIVU : OP_DIV); return;
    case ND_MOD: gen_op(g, u ? OP_MODU : OP_MOD); return;
    case ND_SHL: gen_op(g, OP_SHL); return;
    case ND_SHR: gen_op(g, u ? OP_SHR : OP_SAR); return;
    case ND_BITAND: gen_op(g, OP_AND); return;
    case ND_BITOR: gen_op(g, OP_OR); return;
    case ND_BITXOR: gen_op(g, OP_XOR); return;
    default: gen_compare(g, kind, u); return;
    }
}

static int power_of_two(const Node *n)
{
    int bits = 0;

    if (n->kind != ND_NUM || n->value == 0 || (n->value & (n->value - 1u)) != 0) {
        return -1;
    }
    while ((n->value >> bits) != 1u) {
        bits++;
    }
    return bits;
}

static void gen_constant_quotient(Gen *g, int shift, int is_unsigned)
{
    if (shift == 0) {
        return;
    }
    if (!is_unsigned) {
        /* SAR rounds down. Bias only negative dividends to truncate toward zero. */
        gen_op(g, OP_DUP);
        gen_imm(g, OP_LIT, 31);
        if (shift == 1) {
            gen_op(g, OP_SHR);
        } else {
            gen_op(g, OP_SAR);
            gen_imm(g, OP_LIT, (1u << shift) - 1u);
            gen_op(g, OP_AND);
        }
        gen_op(g, OP_ADD);
    }
    gen_imm(g, OP_LIT, (uint32_t)shift);
    gen_op(g, is_unsigned ? OP_SHR : OP_SAR);
}

/* The right operand of b and b's operator, with the left operand already on the stack. */
void gen_rhs_op(Gen *g, Node *b)
{
    int is_unsigned = b->type->is_unsigned;
    int shift = -1;

    if (b->kind == ND_MUL || b->kind == ND_DIV || (b->kind == ND_MOD && is_unsigned)) {
        shift = power_of_two(b->rhs);
    }
    if (shift >= 0 && b->kind == ND_MUL) {
        if (shift != 0) {
            gen_imm(g, OP_LIT, (uint32_t)shift);
            gen_op(g, OP_SHL);
        }
        return;
    }
    if (shift >= 0 && b->kind == ND_DIV && (is_unsigned || shift < 31)) {
        gen_constant_quotient(g, shift, is_unsigned);
        return;
    }
    if (shift >= 0 && b->kind == ND_MOD && is_unsigned) {
        gen_imm(g, OP_LIT, (1u << shift) - 1u);
        gen_op(g, OP_AND);
        return;
    }
    gen_expr(g, b->rhs);
    gen_binop(g, b->kind, b->kind >= ND_EQ ? b->lhs->type : b->type);
}
