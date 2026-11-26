#include "gen.h"

#include <stdlib.h>

/* Statements, local initializers and returns. Each statement starts and ends with the
 * function's part of the data stack empty. */

static void push_jump(Gen *g, const Node *target, int break_id, int continue_id)
{
    g->jumps = gen_grow(g->jumps, &g->jump_cap, g->jump_count + 1, sizeof *g->jumps);
    g->jumps[g->jump_count].target = target;
    g->jumps[g->jump_count].break_id = break_id;
    g->jumps[g->jump_count].continue_id = continue_id;
    g->jump_count++;
}

static const Jump *find_jump(Gen *g, const Node *target)
{
    int i;

    for (i = g->jump_count - 1; i >= 0; i--) {
        if (g->jumps[i].target == target) {
            return &g->jumps[i];
        }
    }
    return NULL;
}

static void gen_break(Gen *g, Node *n)
{
    const Jump *j = find_jump(g, n->target);

    if (j == NULL || (n->kind == ND_CONTINUE && j->continue_id < 0)) {
        gen_internal_error(n, "this jump");
        return;
    }
    gen_jump(g, OP_JMP, n->kind == ND_BREAK ? j->break_id : j->continue_id);
}

/* Frame slots are word aligned, so a string is stored a word at a time where it can be. */
static void gen_init_bytes(Gen *g, int32_t base, const InitItem *item, int zero_filled)
{
    int k = 0;

    while (k < item->len) {
        int32_t at = base + item->offset + k;
        uint32_t w = 0;
        int width = (at % 4 == 0 && k + 4 <= item->len) ? 4 : 1;
        int i;

        for (i = width - 1; i >= 0; i--) {
            w = (w << 8) | (unsigned char)item->bytes[k + i];
        }
        if (w != 0 || !zero_filled) {
            gen_imm(g, OP_LIT, w);
            if (width == 4) {
                gen_imm(g, OP_STL, (uint32_t)at);
            } else {
                gen_imm(g, OP_LEAL, (uint32_t)at);
                gen_op(g, OP_STOREB);
            }
        }
        k += width;
    }
}

static void gen_init_item(Gen *g, int32_t base, const InitItem *item, int zero_filled)
{
    int32_t at = base + item->offset;

    if (item->bytes != NULL) {
        gen_init_bytes(g, base, item, zero_filled);
    } else if (type_is_record(item->type)) {
        gen_imm(g, OP_LEAL, (uint32_t)at);
        gen_addr(g, item->expr);
        gen_copy(g, item->type);
        gen_op(g, OP_DROP);
    } else {
        gen_expr(g, item->expr);
        if (gen_is_word(item->type) && item->offset % 4 == 0) {
            gen_imm(g, OP_STL, (uint32_t)at);
        } else {
            gen_imm(g, OP_LEAL, (uint32_t)at);
            gen_store(g, item->type);
        }
    }
}

void gen_local_init(Gen *g, Obj *obj, Init *init)
{
    int32_t base = gen_slot(g, obj);
    const InitItem *item;

    if (init == NULL) {
        return;
    }
    if (init->zero_fill) {
        gen_zero_slot(g, base, obj->type->size);
    }
    for (item = init->items; item != NULL; item = item->next) {
        gen_init_item(g, base, item, init->zero_fill);
    }
}

/* With value NULL this is the fall-through at the end of the body: main returns 0, a record
 * function its result pointer and any other non-void function 0. */
void gen_return(Gen *g, Node *value)
{
    const Type *ret = g->fn->type->base;

    if (type_is_record(ret)) {
        gen_imm(g, OP_LDL, (uint32_t)g->ret_slot);
        if (value != NULL) {
            gen_addr(g, value);
            gen_copy(g, ret);
        }
    } else if (value != NULL && value->type->kind != TY_VOID) {
        gen_expr(g, value);
    } else if (value != NULL) {
        gen_discard(g, value);
    } else if (ret->kind != TY_VOID) {
        gen_imm(g, OP_LIT, 0);
    }
    gen_op(g, OP_LEAVE);
    gen_op(g, OP_RET);
}

/* An else-if chain is walked in a loop, so its length costs no host recursion. */
static void gen_if(Gen *g, Node *n)
{
    int end = gen_new_label(g);

    for (;;) {
        int els = gen_new_label(g);

        gen_branch_false(g, n->cond, els);
        gen_stmt(g, n->then);
        if (n->els == NULL) {
            gen_label(g, els);
            break;
        }
        gen_jump(g, OP_JMP, end);
        gen_label(g, els);
        if (n->els->kind != ND_IF) {
            gen_stmt(g, n->els);
            break;
        }
        n = n->els;
    }
    gen_label(g, end);
}

/* while, do and for: top, continue and break labels around cond, body and inc. */
static void gen_loop(Gen *g, Node *n)
{
    int top = gen_new_label(g);
    int next = gen_new_label(g);
    int end = gen_new_label(g);

    if (n->kind == ND_FOR && n->for_init != NULL) {
        gen_stmt(g, n->for_init);
    }
    push_jump(g, n, end, next);
    gen_label(g, top);
    if (n->kind != ND_DO && n->cond != NULL) {
        gen_branch_false(g, n->cond, end);
    }
    gen_stmt(g, n->body);
    gen_label(g, next);
    if (n->kind == ND_FOR && n->inc != NULL) {
        gen_discard(g, n->inc);
    }
    if (n->kind == ND_DO) {
        gen_branch_false(g, n->cond, end);
    }
    gen_jump(g, OP_JMP, top);
    gen_label(g, end);
    g->jump_count--;
}

/* A chain of compares against the switch value, which is dropped before any jump. */
static void gen_switch(Gen *g, Node *n)
{
    Switch *sw;
    const Node *c;
    int end = gen_new_label(g);
    int i = 0;

    g->switches = gen_grow(g->switches, &g->switch_cap, g->switch_count + 1, sizeof *g->switches);
    sw = &g->switches[g->switch_count];
    sw->count = 0;
    for (c = n->cases; c != NULL; c = c->case_next) {
        sw->count++;
    }
    sw->cases = malloc(sizeof *sw->cases * (size_t)(sw->count + 1));
    sw->ids = malloc(sizeof *sw->ids * (size_t)(sw->count + 1));
    if (sw->cases == NULL || sw->ids == NULL) {
        abort();
    }
    sw->pos = 0;
    sw->default_id = n->default_case != NULL ? gen_new_label(g) : end;
    gen_expr(g, n->cond);
    for (c = n->cases; c != NULL; c = c->case_next, i++) {
        int skip = gen_new_label(g);

        sw->cases[i] = c;
        sw->ids[i] = gen_new_label(g);
        gen_op(g, OP_DUP);
        gen_imm(g, OP_LIT, c->value);
        gen_op(g, OP_EQ);
        gen_jump(g, OP_JZ, skip);
        gen_op(g, OP_DROP);
        gen_jump(g, OP_JMP, sw->ids[i]);
        gen_label(g, skip);
    }
    gen_op(g, OP_DROP);
    gen_jump(g, OP_JMP, sw->default_id);
    g->switch_count++;
    push_jump(g, n, end, -1);
    gen_stmt(g, n->body);
    g->jump_count--;
    g->switch_count--;
    free(g->switches[g->switch_count].cases);
    free(g->switches[g->switch_count].ids);
    gen_label(g, end);
}

/* Cases appear in the body in the order of the switch's list. */
static int case_label(Gen *g, const Node *n)
{
    Switch *sw = g->switch_count > 0 ? &g->switches[g->switch_count - 1] : NULL;
    int i;

    if (sw == NULL) {
        return -1;
    }
    if (n->kind == ND_DEFAULT) {
        return sw->default_id;
    }
    for (i = sw->pos; i < sw->count; i++) {
        if (sw->cases[i] == n) {
            sw->pos = i + 1;
            return sw->ids[i];
        }
    }
    for (i = 0; i < sw->count; i++) {
        if (sw->cases[i] == n) {
            return sw->ids[i];
        }
    }
    return -1;
}

static void gen_labeled(Gen *g, Node *n)
{
    int id;

    if (n->kind == ND_LABEL) {
        id = gen_label_ref(g, n->label->id);
    } else {
        id = case_label(g, n);
    }
    if (id < 0) {
        gen_internal_error(n, "this label");
        return;
    }
    gen_label(g, id);
    gen_stmt(g, n->body);
}

void gen_stmt(Gen *g, Node *n)
{
    Node *s;

    switch (n->kind) {
    case ND_BLOCK:
        for (s = n->body; s != NULL; s = s->next) {
            gen_stmt(g, s);
        }
        return;
    case ND_EXPR_STMT: gen_discard(g, n->lhs); return;
    case ND_DECL: gen_local_init(g, n->obj, n->init); return;
    case ND_IF: gen_if(g, n); return;
    case ND_WHILE:
    case ND_DO:
    case ND_FOR: gen_loop(g, n); return;
    case ND_SWITCH: gen_switch(g, n); return;
    case ND_CASE:
    case ND_DEFAULT:
    case ND_LABEL: gen_labeled(g, n); return;
    case ND_BREAK:
    case ND_CONTINUE: gen_break(g, n); return;
    case ND_RETURN: gen_return(g, n->lhs); return;
    case ND_GOTO: gen_jump(g, OP_JMP, gen_label_ref(g, n->label->id)); return;
    default: gen_internal_error(n, "this statement"); return;
    }
}
