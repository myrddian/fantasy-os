#include "value_state.h"

#include <stdlib.h>
#include <string.h>

/* The value-state table (value_state.h): value numbers, whether each is valid, and the model of
 * the stack. Two values are equal when the same operation applies to equal operands. A value
 * the kill rules end stays in its bucket, but a lookup passes it by, so the next computation of
 * the same expression is a new value with a new first copy. */

void *value_allocate(size_t count, size_t size)
{
    void *p = malloc((count > 0 ? count : 1) * size);

    if (p == NULL) {
        abort();
    }
    return p;
}

static uint32_t hash(uint8_t op, uint8_t kind, uint32_t imm, int ref, int a, int b)
{
    uint32_t h = (uint32_t)op * 0x9E3779B1u;

    h = (h ^ kind) * 0x85EBCA6Bu;
    h = (h ^ imm) * 0xC2B2AE35u;
    h = (h ^ (uint32_t)ref) * 0x27D4EB2Fu;
    h = (h ^ (uint32_t)a) * 0x165667B1u;
    h = (h ^ (uint32_t)b) * 0x9E3779B1u;
    return h ^ (h >> 15);
}

static int new_value(Scan *s, uint8_t op, uint8_t kind, uint32_t imm, int ref, int a, int b)
{
    Value *v = &s->values[s->value_count];

    memset(v, 0, sizeof *v);
    v->op = op;
    v->kind = kind;
    v->imm = imm;
    v->ref = ref;
    v->a = a;
    v->b = b;
    v->next = -1;
    v->region = -1;
    v->source = -1;
    v->group = -1;
    v->cls = VALUE_COMPUTED;
    v->valid = 1;
    v->target = -1;
    return s->value_count++;
}

int value_opaque(Scan *s)
{
    int v = new_value(s, OP_NOP, 0xffu, 0, -1, -1, -1);

    s->values[v].valid = 0;
    return v;
}

int value_intern(Scan *s, uint8_t op, uint8_t kind, uint32_t imm, int ref, int a, int b)
{
    uint32_t h = hash(op, kind, imm, ref, a, b) & s->mask;
    int k;

    for (k = s->buckets[h]; k >= 0; k = s->values[k].next) {
        const Value *v = &s->values[k];

        if (v->valid && v->op == op && v->kind == kind && v->imm == imm && v->ref == ref &&
            v->a == a && v->b == b) {
            return k;
        }
    }
    k = new_value(s, op, kind, imm, ref, a, b);
    s->values[k].next = s->buckets[h];
    s->buckets[h] = k;
    return k;
}

/* A new region knows nothing: its memory values go, and its loads and locals name it. */
void value_region(Scan *s)
{
    value_kill_memory(s);
    s->region++;
    s->top = 0;
}

void value_need(Scan *s, int n)
{
    int add = n - s->top;
    int k;

    if (add <= 0) {
        return;
    }
    memmove(s->stack + add, s->stack, (size_t)s->top * sizeof *s->stack);
    for (k = 0; k < add; k++) {
        s->stack[k].value = value_opaque(s);
        s->stack[k].clean = 0;
        s->stack[k].start = -1;
        s->stack[k].end = -1;
    }
    s->top = n;
}

Entry value_pop(Scan *s)
{
    value_need(s, 1);
    return s->stack[--s->top];
}

void value_push_opaque(Scan *s)
{
    Entry e;

    e.value = value_opaque(s);
    e.start = -1;
    e.end = -1;
    e.clean = 0;
    s->stack[s->top++] = e;
}

/* A use of v's first copy; any use inside it is now part of it. */
static void add_use(Scan *s, Value *v, int start, int end)
{
    ValuePlan *p = s->plan;
    ValueUse *use;
    int k;

    for (k = p->use_count - 1; k >= 0 && p->uses[k].start >= start; k--) {
        p->uses[k].live = 0;
    }
    if (v->group < 0) {
        ValueGroup *group = &p->groups[p->group_count];

        group->source = v->source;
        group->last = -1;
        group->benefit = 0;
        group->temp = -1;
        group->cls = v->cls;
        v->group = p->group_count++;
    }
    use = &p->uses[p->use_count++];
    use->start = start;
    use->end = end;
    use->group = v->group;
    use->live = 1;
}

void value_produce(Scan *s, int i, int value, int start, int clean, int candidate)
{
    Entry *e = &s->stack[s->top++];
    Value *v = &s->values[value];

    e->value = value;
    e->start = start;
    e->end = i;
    e->clean = clean;
    if (!candidate) {
        return;
    }
    if (v->region != s->region) {
        v->region = s->region;
        v->source = i;
        v->group = -1;
    } else if (clean) {
        add_use(s, v, start, i);
    }
}

int value_version(Scan *s, uint32_t offset, int bump)
{
    int k;

    for (k = 0; k < s->local_count && s->locals[k].offset != offset; k++) {
    }
    if (k == s->local_count) {
        s->locals[k].offset = offset;
        s->locals[k].version = 0;
        s->local_count++;
    }
    if (bump) {
        s->locals[k].version = ++s->versions;
    }
    return s->locals[k].version;
}

int value_aliased(const Scan *s, uint32_t offset)
{
    return s->has_alias && (int32_t)offset >= s->alias_floor;
}
