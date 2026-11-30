#include "value_guides.h"

#include <stdlib.h>
#include <string.h>

/* Which values are held and in which temporary (value_model.h). The guides weigh each group. A
 * group whose first copy lies inside a use of another goes, since that use's instructions go.
 * The groups are then given temporaries, the largest benefit first, sharing one where their spans
 * from the first copy to the last use do not overlap. */

/* The switch dispatch `LIT table; ADD; LOAD; JMPI` must stay whole for the flow to read it. */
static int before_table(const StackFunction *f, int i)
{
    int k;

    for (k = i + 1; k <= i + 3 && k < f->end; k++) {
        if (f->image->code[k].op == OP_JMPI) {
            return 1;
        }
    }
    return 0;
}

static int weight_at(const StackFunction *f, int i)
{
    return (int)f->loop[i - f->begin];
}

/* The conditional branches from the first copy at source to a use at start: the use runs only
 * on the paths that fall through each of them. */
static int branches_between(const StackFunction *f, int source, int start)
{
    int branches = 0;
    int i;

    for (i = source + 1; i < start; i++) {
        branches += f->image->code[i].op == OP_JZ;
    }
    return branches;
}

/* The locals the stack-locals pass would open for free by their first store (stack_locals_open.c)
 * that a first copy at source stops it opening: the opening ends at the first store of a slot
 * that is not the statement's whole value, which DUP; STL is, and the STLs of whole statements
 * after it, up to the first branch or label, would open their locals. */
static int opening_lost(const StackFunction *f, int source)
{
    const Insn *code = f->image->code;
    int lost = 0;
    int i;

    for (i = f->begin + 1; i < f->end && f->depth[i - f->begin] >= 0; i++) {
        Op op = code[i].op;

        if (op == OP_LABEL || op == OP_JMP || op == OP_JZ || op == OP_JMPI || op == OP_LEAVE ||
            op == OP_RET || op == OP_HALT) {
            break;
        }
        if (i > source && op == OP_STL && f->depth[i - f->begin] == 1) {
            lost++;
        }
    }
    return i > source ? lost : 0;
}

/* temp is -2 while a group may still be held and -1 once it will not be. */
static void weigh(const StackFunction *f, ValuePlan *p)
{
    const Insn *code = f->image->code;
    int k;

    for (k = 0; k < p->group_count; k++) {
        ValueGroup *g = &p->groups[k];

        g->benefit = -guide_hold_cost(weight_at(f, g->source), opening_lost(f, g->source));
        g->temp = before_table(f, g->source) ? -1 : -2;
    }
    for (k = 0; k < p->use_count; k++) {
        const ValueUse *use = &p->uses[k];
        ValueGroup *g = &p->groups[use->group];
        int32_t saved;

        if (!use->live) {
            continue;
        }
        saved = guide_use_saving(code, use->start, use->end, weight_at(f, use->end),
                                 branches_between(f, g->source, use->start));
        g->benefit = guide_add(g->benefit, saved);
        g->last = use->end > g->last ? use->end : g->last;
        if (before_table(f, use->end)) {
            g->temp = -1;
        }
    }
    for (k = 0; k < p->group_count; k++) {
        if (p->groups[k].benefit <= 0) {
            p->groups[k].temp = -1;
        }
    }
}

/* Drops the groups whose first copy a held use replaces, until none is left. */
static void resolve(const StackFunction *f, ValuePlan *p)
{
    int count = f->end - f->begin;
    char *covered = malloc((size_t)count);
    int changed = 1;

    if (covered == NULL) {
        abort();
    }
    while (changed) {
        int k;

        changed = 0;
        memset(covered, 0, (size_t)count);
        for (k = 0; k < p->use_count; k++) {
            const ValueUse *use = &p->uses[k];
            int i;

            if (use->live && p->groups[use->group].temp != -1) {
                for (i = use->start; i <= use->end; i++) {
                    covered[i - f->begin] = 1;
                }
            }
        }
        for (k = 0; k < p->group_count; k++) {
            if (p->groups[k].temp != -1 && covered[p->groups[k].source - f->begin]) {
                p->groups[k].temp = -1;
                changed = 1;
            }
        }
    }
    free(covered);
}

static int overlaps(const ValuePlan *p, int temp, const ValueGroup *g)
{
    int k;

    for (k = 0; k < p->group_count; k++) {
        const ValueGroup *o = &p->groups[k];

        if (o->temp == temp && o->source <= g->last && g->source <= o->last) {
            return 1;
        }
    }
    return 0;
}

int value_plan(const StackFunction *f, ValuePlan *p, int limit)
{
    weigh(f, p);
    resolve(f, p);
    p->temps = 0;
    for (;;) {
        ValueGroup *best = NULL;
        int k;
        int t;

        for (k = 0; k < p->group_count; k++) {
            if (p->groups[k].temp == -2 && (best == NULL || p->groups[k].benefit > best->benefit)) {
                best = &p->groups[k];
            }
        }
        if (best == NULL) {
            break;
        }
        best->temp = -3; /* placing */
        for (t = 0; t < p->temps && overlaps(p, t, best); t++) {
        }
        if (t == p->temps && p->temps < limit) {
            p->temps++;
        }
        best->temp = t < p->temps ? t : -1;
    }
    return p->temps;
}
