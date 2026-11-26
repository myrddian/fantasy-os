#include "ast.h"

/*
 * Constant expressions (C99 6.6). Values are 32-bit patterns computed with unsigned
 * arithmetic, so the result is the same on the host and on CONS-32; the node types say
 * where signed semantics apply. Division by zero, shift counts outside 0..31 and signed
 * INT_MIN / -1 make an expression non-constant.
 */

static uint32_t fold(Node *n, int *ok);

static long to_long(uint32_t v)
{
    if ((v & 0x80000000u) == 0) {
        return (long)v;
    }
    return -(long)(~v) - 1;
}

/* The value of v converted to the integer type t (6.3.1.2, 6.3.1.3). */
static uint32_t convert(uint32_t v, const Type *t)
{
    switch (t->kind) {
    case TY_BOOL: return v != 0;
    case TY_CHAR:
        v &= 0xFFu;
        return !t->is_unsigned && (v & 0x80u) != 0 ? v | 0xFFFFFF00u : v;
    case TY_SHORT:
        v &= 0xFFFFu;
        return !t->is_unsigned && (v & 0x8000u) != 0 ? v | 0xFFFF0000u : v;
    default: return v;
    }
}

static int is_signed(const Type *t)
{
    return type_is_integer(t) && !t->is_unsigned;
}

static uint32_t divide(Node *n, uint32_t a, uint32_t b, int *ok)
{
    long q;
    long r;

    if (b == 0 || (is_signed(n->type) && a == 0x80000000u && b == 0xFFFFFFFFu)) {
        *ok = 0;
        return 0;
    }
    if (!is_signed(n->type)) {
        return n->kind == ND_DIV ? a / b : a % b;
    }
    q = to_long(a) / to_long(b);
    r = to_long(a) % to_long(b);
    return (uint32_t)(n->kind == ND_DIV ? q : r);
}

static uint32_t shift(Node *n, uint32_t a, uint32_t count, int *ok)
{
    if (count > 31u) {
        *ok = 0;
        return 0;
    }
    if (n->kind == ND_SHL) {
        return a << count;
    }
    if (is_signed(n->type) && (a & 0x80000000u) != 0) {
        return ~(~a >> count);
    }
    return a >> count;
}

static uint32_t compare(Node *n, uint32_t a, uint32_t b)
{
    if (is_signed(n->lhs->type)) {
        a ^= 0x80000000u;
        b ^= 0x80000000u;
    }
    switch (n->kind) {
    case ND_EQ: return a == b;
    case ND_NE: return a != b;
    case ND_LT: return a < b;
    case ND_LE: return a <= b;
    case ND_GT: return a > b;
    default: return a >= b;
    }
}

static uint32_t binary(Node *n, int *ok)
{
    uint32_t a = fold(n->lhs, ok);
    uint32_t b = fold(n->rhs, ok);

    switch (n->kind) {
    case ND_ADD: return a + b;
    case ND_SUB: return a - b;
    case ND_MUL: return a * b;
    case ND_DIV:
    case ND_MOD: return divide(n, a, b, ok);
    case ND_SHL:
    case ND_SHR: return shift(n, a, b, ok);
    case ND_BITAND: return a & b;
    case ND_BITOR: return a | b;
    case ND_BITXOR: return a ^ b;
    default: return compare(n, a, b);
    }
}

static uint32_t eval_cast(Node *n, int *ok)
{
    Obj *sym = NULL;
    long offset = 0;

    if (!type_is_integer(n->type)) {
        *ok = 0;
        return 0;
    }
    if (n->lhs->type->kind == TY_PTR) {
        /* An address that is a plain number, as in the classic offsetof. */
        if (!const_eval_reloc(n->lhs, &sym, &offset) || sym != NULL) {
            *ok = 0;
        }
        return convert((uint32_t)offset, n->type);
    }
    return convert(fold(n->lhs, ok), n->type);
}

static uint32_t fold(Node *n, int *ok)
{
    if (!*ok) {
        return 0;
    }
    if (n->type == NULL || n->type->kind == TY_PTR || !type_is_integer(n->type)) {
        *ok = 0;
        return 0;
    }
    switch (n->kind) {
    case ND_NUM: return n->value;
    case ND_CAST: return eval_cast(n, ok);
    case ND_NEG: return 0u - fold(n->lhs, ok);
    case ND_BITNOT: return ~fold(n->lhs, ok);
    case ND_NOT: return fold(n->lhs, ok) == 0;
    case ND_LOGAND: return fold(n->lhs, ok) != 0 && fold(n->rhs, ok) != 0;
    case ND_LOGOR: return fold(n->lhs, ok) != 0 || fold(n->rhs, ok) != 0;
    case ND_COND: return fold(n->cond, ok) != 0 ? fold(n->then, ok) : fold(n->els, ok);
    default: break;
    }
    if (n->kind >= ND_ADD && n->kind <= ND_GE) {
        return binary(n, ok);
    }
    *ok = 0;
    return 0;
}

long const_eval(Node *n, int *ok)
{
    *ok = 1;
    return to_long(fold(n, ok));
}

static int address_of(Node *n, Obj **sym, uint32_t *offset);

/* The value of a pointer or 4-byte integer constant: a symbol plus an offset. */
static int value_of(Node *n, Obj **sym, uint32_t *offset)
{
    int ok = 1;
    uint32_t delta;
    uint32_t cond;

    switch (n->kind) {
    case ND_ADDR: return address_of(n->lhs, sym, offset);
    case ND_CAST:
        if (n->type->size == 4 && n->lhs->type->size == 4 && type_is_scalar(n->lhs->type)) {
            return value_of(n->lhs, sym, offset);
        }
        break;
    case ND_ADD:
    case ND_SUB:
        if (n->type->kind != TY_PTR || !value_of(n->lhs, sym, offset)) {
            break;
        }
        delta = fold(n->rhs, &ok);
        *offset = n->kind == ND_ADD ? *offset + delta : *offset - delta;
        return ok;
    case ND_COND:
        cond = fold(n->cond, &ok);
        return ok && value_of(cond != 0 ? n->then : n->els, sym, offset);
    default: break;
    }
    *sym = NULL;
    *offset = fold(n, &ok);
    return ok;
}

static int address_of(Node *n, Obj **sym, uint32_t *offset)
{
    switch (n->kind) {
    case ND_VAR:
        if (n->obj->is_local) {
            return 0;
        }
        *sym = n->obj;
        *offset = 0;
        return 1;
    case ND_MEMBER:
        if (!address_of(n->lhs, sym, offset)) {
            return 0;
        }
        *offset += (uint32_t)n->member->offset;
        return 1;
    case ND_DEREF: return value_of(n->lhs, sym, offset);
    default: return 0;
    }
}

int const_eval_reloc(Node *n, Obj **sym, long *offset)
{
    uint32_t value = 0;
    int ok;

    *sym = NULL;
    ok = value_of(n, sym, &value);
    *offset = to_long(value);
    return ok;
}
