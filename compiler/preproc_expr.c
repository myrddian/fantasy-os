#include "preproc_internal.h"

#include "diag.h"

#include <string.h>

/*
 * #if and #elif expressions (C99 6.10.1). C99 evaluates them in intmax_t and uintmax_t. CONS-32
 * has no long long, so both are 32 bits here: int and unsigned arithmetic, wrapping modulo 2^32
 * for unsigned values. Character constants have the target's value (char is signed). Right
 * shifts of negative values are arithmetic. Identifiers left after macro replacement are 0.
 */

typedef struct Value {
    uint32_t v;
    int is_unsigned;
} Value;

typedef struct Expr {
    Pp *pp;
    Token *tok;
    int evaluate; /* 0 inside the unevaluated side of &&, || and ?: */
    int failed;
} Expr;

static Value parse_conditional(Expr *e);

static void fail(Expr *e, const Token *t, const char *message)
{
    if (!e->failed) {
        diag_error(t->file, t->line, t->col, message, t->kind == TK_EOF ? "end of line" : t->text);
    }
    e->failed = 1;
}

static int32_t as_signed(uint32_t v)
{
    return v <= 0x7FFFFFFFu ? (int32_t)v : -(int32_t)(~v) - 1;
}

static Value make(uint32_t v, int is_unsigned)
{
    Value r;

    r.v = v;
    r.is_unsigned = is_unsigned;
    return r;
}

static int precedence(const Token *t)
{
    static const char *const ops[] = {"||", "&&", "|", "^", "&", "==", "!=", "<", ">", "<=",
                                      ">=", "<<", ">>", "+", "-", "*", "/", "%"};
    static const int levels[] = {1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 7, 8, 8, 9, 9, 10, 10, 10};
    size_t i;

    for (i = 0; i < sizeof levels / sizeof levels[0]; i++) {
        if (token_is(t, ops[i])) {
            return levels[i];
        }
    }
    return 0;
}

static Value divide(Expr *e, const Token *op, Value a, Value b, int u)
{
    int32_t x = as_signed(a.v);
    int32_t y = as_signed(b.v);
    int remainder = op->text[0] == '%';

    if (b.v == 0u) {
        if (e->evaluate) {
            fail(e, op, "division by zero in #if");
        }
        return make(0u, u);
    }
    if (u) {
        return make(remainder ? a.v % b.v : a.v / b.v, 1);
    }
    if (x == (int32_t)(-2147483647 - 1) && y == -1) {
        return make(remainder ? 0u : a.v, 0);
    }
    return make((uint32_t)(remainder ? x % y : x / y), 0);
}

static Value shift(Expr *e, const Token *op, Value a, Value b)
{
    uint32_t count = b.v;

    if ((!b.is_unsigned && as_signed(count) < 0) || count >= 32u) {
        if (e->evaluate) {
            fail(e, op, "shift count out of range in #if");
        }
        return make(0u, a.is_unsigned);
    }
    if (op->text[0] == '<') {
        return make(a.v << count, a.is_unsigned);
    }
    if (a.is_unsigned || as_signed(a.v) >= 0) {
        return make(a.v >> count, a.is_unsigned);
    }
    return make(~(~a.v >> count), 0);
}

static Value compare(const Token *op, Value a, Value b, int u)
{
    int less = u ? a.v < b.v : as_signed(a.v) < as_signed(b.v);
    int greater = u ? a.v > b.v : as_signed(a.v) > as_signed(b.v);
    const char *s = op->text;
    int r;

    if (strcmp(s, "<") == 0) {
        r = less;
    } else if (strcmp(s, ">") == 0) {
        r = greater;
    } else if (strcmp(s, "<=") == 0) {
        r = !greater;
    } else if (strcmp(s, ">=") == 0) {
        r = !less;
    } else if (strcmp(s, "==") == 0) {
        r = a.v == b.v;
    } else {
        r = a.v != b.v;
    }
    return make((uint32_t)r, 0);
}

static Value apply(Expr *e, const Token *op, Value a, Value b)
{
    int u = a.is_unsigned || b.is_unsigned;

    switch (op->text[0]) {
    case '*': return make(a.v * b.v, u);
    case '/':
    case '%': return divide(e, op, a, b, u);
    case '+': return make(a.v + b.v, u);
    case '-': return make(a.v - b.v, u);
    case '&': return make(a.v & b.v, u);
    case '^': return make(a.v ^ b.v, u);
    case '|': return make(a.v | b.v, u);
    default: break;
    }
    if (token_is(op, "<<") || token_is(op, ">>")) {
        return shift(e, op, a, b);
    }
    return compare(op, a, b, u);
}

static Value parse_primary(Expr *e)
{
    Token *t = e->tok;
    uint32_t value = 0;
    unsigned flags = 0;

    e->tok = t->next;
    if (t->kind == TK_NUMBER) {
        if (!literal_int(t, &value, &flags)) {
            e->failed = 1;
        }
        return make(value, (flags & TF_UNSIGNED) != 0 || value > 0x7FFFFFFFu);
    }
    if (t->kind == TK_CHAR) {
        if (!literal_char(t, &value)) {
            e->failed = 1;
        }
        return make(value, 0);
    }
    if (t->kind == TK_IDENT) {
        return make(0u, 0);
    }
    if (token_is(t, "(")) {
        Value inner = parse_conditional(e);

        if (!token_is(e->tok, ")")) {
            fail(e, e->tok, "expected ')' in #if, found %s");
        } else {
            e->tok = e->tok->next;
        }
        return inner;
    }
    e->tok = t;
    fail(e, t, t->kind == TK_EOF ? "missing expression in #if" : "unexpected '%s' in #if");
    return make(0u, 0);
}

static Value parse_unary(Expr *e)
{
    Token *op = e->tok;
    Value v;

    if (token_is(op, "+") || token_is(op, "-") || token_is(op, "~") || token_is(op, "!")) {
        e->tok = op->next;
        v = parse_unary(e);
        switch (op->text[0]) {
        case '-': return make(0u - v.v, v.is_unsigned);
        case '~': return make(~v.v, v.is_unsigned);
        case '!': return make(v.v == 0u ? 1u : 0u, 0);
        default: return v;
        }
    }
    return parse_primary(e);
}

static Value parse_binary(Expr *e, int min_level)
{
    Value lhs = parse_unary(e);

    for (;;) {
        Token *op = e->tok;
        int level = precedence(op);
        int saved = e->evaluate;
        Value rhs;

        if (level == 0 || level < min_level || e->failed) {
            return lhs;
        }
        e->tok = op->next;
        if (level <= 2) {
            int truth = lhs.v != 0u;

            if (truth == (level == 1)) {
                e->evaluate = 0;
            }
            rhs = parse_binary(e, level + 1);
            e->evaluate = saved;
            truth = level == 1 ? truth || rhs.v != 0u : truth && rhs.v != 0u;
            lhs = make((uint32_t)truth, 0);
        } else {
            rhs = parse_binary(e, level + 1);
            lhs = apply(e, op, lhs, rhs);
        }
    }
}

static Value parse_conditional(Expr *e)
{
    Value c = parse_binary(e, 1);
    int saved = e->evaluate;
    Value a;
    Value b;

    if (!token_is(e->tok, "?") || e->failed) {
        return c;
    }
    e->tok = e->tok->next;
    e->evaluate = saved && c.v != 0u;
    a = parse_conditional(e);
    if (!token_is(e->tok, ":")) {
        fail(e, e->tok, "expected ':' in #if, found %s");
        return c;
    }
    e->tok = e->tok->next;
    e->evaluate = saved && c.v == 0u;
    b = parse_conditional(e);
    e->evaluate = saved;
    return make(c.v != 0u ? a.v : b.v, a.is_unsigned || b.is_unsigned);
}

/* Replaces "defined X" and "defined ( X )" with 1 or 0 before macro replacement. */
static Token *replace_defined(Pp *pp, Token *t)
{
    Token head;
    Token *tail = &head;

    while (t->kind != TK_EOF) {
        Token *name = t->next;
        Token *after;
        int paren;

        if (t->kind != TK_IDENT || strcmp(t->text, "defined") != 0) {
            tail->next = t;
            tail = t;
            t = t->next;
            continue;
        }
        paren = token_is(name, "(");
        name = paren ? name->next : name;
        after = name->next;
        if (name->kind != TK_IDENT || (paren && !token_is(after, ")"))) {
            diag_error(t->file, t->line, t->col, "operator 'defined' requires an identifier");
            return NULL;
        }
        tail->next = pp_copy(pp, t);
        tail = tail->next;
        tail->kind = TK_NUMBER;
        tail->text = macro_find(pp, name->text) != NULL ? "1" : "0";
        tail->len = 1;
        t = paren ? after->next : after;
    }
    tail->next = t;
    return head.next;
}

int pp_eval_if(Pp *pp, const Token *directive, Token *line)
{
    Expr e;
    Value v;

    line = replace_defined(pp, line);
    if (line == NULL) {
        return 0;
    }
    line = macro_expand_all(pp, line);
    if (line->kind == TK_EOF) {
        diag_error(directive->file, directive->line, directive->col, "#%s with no expression",
                   directive->text);
        return 0;
    }
    e.pp = pp;
    e.tok = line;
    e.evaluate = 1;
    e.failed = 0;
    v = parse_conditional(&e);
    if (!e.failed && e.tok->kind != TK_EOF) {
        fail(&e, e.tok, "missing binary operator before '%s' in #if");
    }
    return !e.failed && v.v != 0u;
}
