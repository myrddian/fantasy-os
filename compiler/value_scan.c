#include "value_guides.h"
#include "value_state.h"

#include <stdlib.h>
#include <string.h>

/* Finds the values a function computes again (value_model.h), one straight-line region at a
 * time. A region starts at a label, after a transfer and after an unreachable entry, so every
 * instruction of it runs after every earlier one, and a value computed there is available to the
 * rest of the region on every path. Phase 1 knows nothing at a label: a join or a loop head is a
 * meet with nothing known. A local's value names its version, which each STL of it changes, and
 * a load's value names its region and stays valid until the kill rules (value_classes.c) end it.
 * A local at or above the lowest offset a LEAL forms may be reached through a pointer, so it is
 * frame memory. */

/* Whether the value just made may be held, as the guides say. */
static int holdable(const Scan *s, int value, const Insn *in)
{
    return guide_holdable((ValueClass)s->values[value].cls, in);
}

static void leaf(Scan *s, int i, const Insn *in)
{
    int a = 0;
    int b = 0;
    int value;

    if (in->op == OP_LDL) {
        a = value_version(s, in->imm, 0);
        b = s->region;
    }
    value = value_intern(s, (uint8_t)in->op, (uint8_t)in->kind, in->imm, in->ref, a, b);
    value_classify(s, value, in);
    value_produce(s, i, value, i, 1, holdable(s, value, in));
}

static int load_width(Op op)
{
    return op == OP_LOAD ? 4 : op == OP_LOADH || op == OP_LOADHS ? 2 : 1;
}

/* A tracked load names its region and address. Any other load is read fresh and is a barrier:
 * what the code read before it is read again after it. */
static void unary(Scan *s, int i, const Insn *in)
{
    Entry x = value_pop(s);
    int clean = x.clean && x.end + 1 == i;
    int load = in->op != OP_NEG && in->op != OP_NOT;
    int value;

    if (load && in->access != ACCESS_TRACKED) {
        value_kill_memory(s);
        value_push_opaque(s);
        return;
    }
    value = value_intern(s, (uint8_t)in->op, 0, 0, -1, x.value, load ? s->region : 0);
    if (load) {
        value_classify_load(s, value, x.value, load_width(in->op));
    }
    value_produce(s, i, value, x.start, clean, holdable(s, value, in));
}

static void binary(Scan *s, int i, const Insn *in)
{
    Entry y = value_pop(s);
    Entry x = value_pop(s);
    int clean = x.clean && y.clean && x.end + 1 == y.start && y.end + 1 == i;
    int value = value_intern(s, (uint8_t)in->op, 0, 0, -1, x.value, y.value);

    value_classify(s, value, in);
    value_produce(s, i, value, x.start, clean, holdable(s, value, in));
}

/* value addr -> (nothing). A fresh or device store is a barrier as a fresh load is. */
static void store(Scan *s, const Insn *in)
{
    Entry addr = value_pop(s);

    value_pop(s);
    if (in->access == ACCESS_FRESH || in->access == ACCESS_DEVICE) {
        value_kill_memory(s);
    } else {
        value_kill_store(s, addr.value, in->op == OP_STORE ? 4 : in->op == OP_STOREH ? 2 : 1);
    }
}

/* DUP, OVER, SWAP, ROT, PICK, XCH and PUT move values; what they move is no longer clean. */
static void shuffle(Scan *s, const Insn *in)
{
    int n = (int)in->imm;
    Entry *t;
    Entry x;

    if (in->op == OP_DUP) {
        n = 0;
    } else if (in->op == OP_OVER || in->op == OP_SWAP) {
        n = 1;
    } else if (in->op == OP_ROT) {
        n = 2;
    }
    value_need(s, n + 1);
    t = s->stack + s->top - 1;
    t[0].clean = 0;
    t[-n].clean = 0;
    if (in->op == OP_DUP || in->op == OP_OVER || in->op == OP_PICK) {
        s->stack[s->top++] = t[-n];
    } else if (in->op == OP_SWAP || in->op == OP_XCH) {
        x = t[0];
        t[0] = t[-n];
        t[-n] = x;
    } else if (in->op == OP_ROT) {
        x = t[-2]; /* a b c -> b c a */
        t[-2] = t[-1];
        t[-1] = t[0];
        t[0] = x;
        t[-2].clean = 0;
        t[-1].clean = 0;
    } else {
        t[-n] = t[0]; /* PUT n */
        s->top--;
    }
}

/* Anything else: its operands go, unknown results come, and memory may have changed. */
static void other(Scan *s, const Insn *in)
{
    int pop;
    int push;
    StackFlow flow = stack_locals_effect(in, &pop, &push);

    if (in->op != OP_LEAVE && in->op != OP_NOP) {
        value_kill_memory(s);
    }
    for (; pop > 0; pop--) {
        value_pop(s);
    }
    for (; push > 0; push--) {
        value_push_opaque(s);
    }
    if (flow != FLOW_NEXT && flow != FLOW_BRANCH) {
        value_region(s);
    }
}

static void step(Scan *s, int i)
{
    const Insn *in = &s->f->image->code[i];

    switch (in->effect ? OP_CALL : in->op) {
    case OP_LIT:
    case OP_LEAL:
    case OP_LDL: leaf(s, i, in); break;
    case OP_LOAD:
    case OP_LOADB:
    case OP_LOADBS:
    case OP_LOADH:
    case OP_LOADHS:
    case OP_NEG:
    case OP_NOT: unary(s, i, in); break;
    case OP_ADD:
    case OP_SUB:
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_EQ:
    case OP_ULT:
    case OP_SHL:
    case OP_SHR:
    case OP_SAR:
    case OP_MUL:
    case OP_DIV:
    case OP_MOD:
    case OP_DIVU:
    case OP_MODU:
    case OP_LT:
    case OP_GT:
    case OP_LE: binary(s, i, in); break;
    case OP_STORE:
    case OP_STOREB:
    case OP_STOREH: store(s, in); break;
    case OP_DUP:
    case OP_OVER:
    case OP_SWAP:
    case OP_ROT:
    case OP_PICK:
    case OP_XCH:
    case OP_PUT: shuffle(s, in); break;
    case OP_DROP: value_pop(s); break;
    case OP_STL:
        value_pop(s);
        value_version(s, in->imm, 1);
        if (value_aliased(s, in->imm)) {
            value_kill_frame_word(s, (int32_t)in->imm);
        }
        break;
    case OP_JZ: value_pop(s); break;
    case OP_LABEL: value_region(s); break;
    default: other(s, in); break;
    }
}

/* Sizes the tables from the stack effects and finds the lowest LEAL. */
static void init(Scan *s, const StackFunction *f, ValuePlan *plan)
{
    const Insn *code = f->image->code;
    int count = f->end - f->begin;
    size_t words = (size_t)count + 1u;
    uint32_t size = 16;
    int i;

    for (i = f->begin; i < f->end; i++) {
        int pop;
        int push;

        stack_locals_effect(&code[i], &pop, &push);
        words += (size_t)pop + (size_t)push + 1u;
        if (code[i].op == OP_LEAL && (!s->has_alias || (int32_t)code[i].imm < s->alias_floor)) {
            s->has_alias = 1;
            s->alias_floor = (int32_t)code[i].imm;
        }
    }
    while (size < 2u * (uint32_t)words) {
        size *= 2u;
    }
    s->f = f;
    s->plan = plan;
    s->values = value_allocate(words, sizeof *s->values);
    s->buckets = value_allocate(size, sizeof *s->buckets);
    s->mask = size - 1u;
    s->stack = value_allocate((size_t)f->peak + STACK_LOCALS_NEAR + 8u, sizeof *s->stack);
    s->locals = value_allocate((size_t)count, sizeof *s->locals);
    s->memory = value_allocate((size_t)count, sizeof *s->memory);
    for (i = 0; i < (int)size; i++) {
        s->buckets[i] = -1;
    }
    plan->uses = value_allocate((size_t)count, sizeof *plan->uses);
    plan->groups = value_allocate((size_t)count, sizeof *plan->groups);
    plan->use_count = 0;
    plan->group_count = 0;
    plan->temps = 0;
}

void value_scan(const StackFunction *f, ValuePlan *plan)
{
    Scan s;
    int i;

    memset(&s, 0, sizeof s);
    init(&s, f, plan);
    value_region(&s);
    for (i = f->begin + 1; i < f->end; i++) {
        if (f->depth[i - f->begin] < 0) {
            value_region(&s);
        } else {
            step(&s, i);
        }
    }
    free(s.values);
    free(s.buckets);
    free(s.stack);
    free(s.locals);
    free(s.memory);
}

void value_plan_free(ValuePlan *plan)
{
    free(plan->uses);
    free(plan->groups);
    plan->uses = NULL;
    plan->groups = NULL;
}
