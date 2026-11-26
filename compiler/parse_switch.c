#include "parse.h"

/* switch statements and their case and default labels (C99 6.8.4.2, 6.8.1). The switch
 * being parsed collects its cases, so duplicates are found as they appear. */

Node *parse_switch(Parser *ps, Node *n)
{
    Node *outer_switch = ps->sw;
    Node *outer_break = ps->breakable;
    Node *e;

    ps_expect(ps, "(");
    e = sema_rvalue(ps, parse_expr(ps));
    ps_expect(ps, ")");
    if (!sema_is_error(e) && !type_is_integer(e->type)) {
        ps_error(ps, e->tok, "statement requires expression of integer type");
        e = sema_error_node(ps, e->tok);
    }
    n->cond = sema_is_error(e) ? e : sema_promote(ps, e);
    n->type = NULL;
    ps->sw = n;
    ps->breakable = n;
    n->body = parse_stmt(ps);
    ps->sw = outer_switch;
    ps->breakable = outer_break;
    return n;
}

static void report_duplicate(Parser *ps, const Node *n, int is_unsigned)
{
    if (is_unsigned || (n->value & 0x80000000u) == 0) {
        ps_error(ps, n->tok, "duplicate case value %u", (unsigned)n->value);
    } else {
        ps_error(ps, n->tok, "duplicate case value -%u", (unsigned)(0u - n->value));
    }
}

/* Task 7 adds HolyC32 case ranges (case a ... b:) here, behind ps->dialect. */
Node *parse_case(Parser *ps, Node *n)
{
    Node *sw = ps->sw;
    Node **link;

    if (sw == NULL) {
        ps_error(ps, n->tok, "case label not within a switch statement");
    }
    if (parse_const_expr(ps, &n->value, "case label") != NULL && sw != NULL) {
        for (link = &sw->cases; *link != NULL; link = &(*link)->case_next) {
            if ((*link)->value == n->value) {
                report_duplicate(ps, n, sw->cond->type->is_unsigned);
                break;
            }
        }
        if (*link == NULL) {
            *link = n;
        }
    }
    ps_expect(ps, ":");
    n->body = parse_stmt(ps);
    return n;
}

Node *parse_default(Parser *ps, Node *n)
{
    if (ps->sw == NULL) {
        ps_error(ps, n->tok, "'default' label not within a switch statement");
    } else if (ps->sw->default_case != NULL) {
        ps_error(ps, n->tok, "multiple default labels in one switch");
    } else {
        ps->sw->default_case = n;
    }
    ps_expect(ps, ":");
    n->body = parse_stmt(ps);
    return n;
}
