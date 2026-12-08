/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "diag.h"

/* The scan emits one ordinary raw body at a time. Only sizes, native-context exclusions and
 * the weight of each evaluated direct call survive. The normal emission then visits the
 * original trees once, including definitions declared after their callers. */
typedef struct InlineFn {
    CallSite *calls;
    const char *refusal;
    int size;
    int copy_cost;
    uint32_t frame;
    int context;
    int indirect;
    int sites;
    int seen;
    int examined;
} InlineFn;

typedef struct InlinePlan {
    Arena arena;
    InlineFn *fn;
    int *work;
    int visit;
} InlinePlan;

static int enabled(const Gen *g)
{
    const CallSite *s;

    for (s = g->prog->direct_calls; s != NULL; s = s->next) {
        if (s->caller != NULL && (g->auto_inline || s->callee->inline_policy == INLINE_ALWAYS)) {
            return 1;
        }
    }
    return 0;
}

/* A descendant can inspect the stack, or call back indirectly into this function. Check
 * paths through every visible body, including large functions never selected themselves. */
static const char *path_refusal(InlinePlan *p, int id)
{
    int n = 0;
    const char *why = p->fn[id].refusal;

    p->visit++;
    p->fn[id].seen = p->visit;
    p->work[n++] = id;
    while (n > 0) {
        CallSite *s;

        for (s = p->fn[p->work[--n]].calls; s != NULL; s = s->next_in_fn) {
            int target = s->callee->id;

            if (s->inline_score == -1) {
                continue; /* an unevaluated call */
            }
            if (target == id) {
                return "recursive call cycle";
            }
            if (!s->callee->is_defined || s->callee->body == NULL) {
                why = "a reachable callee has no visible definition";
            } else if (p->fn[target].context) {
                why = "a reachable callee observes native context";
            } else if (p->fn[target].indirect) {
                why = "possible recursion through an indirect call";
            }
            if (p->fn[target].seen != p->visit) {
                p->fn[target].seen = p->visit;
                p->work[n++] = target;
            }
        }
    }
    return why;
}

/* Binary search the ordered CFG blocks. Unreachable calls get no automatic weight. */
static int weight(const SsaFunc *cfg, int pc)
{
    int lo = 0;
    int hi = cfg->nblocks;

    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        const SsaBlock *b = &cfg->blocks[mid];

        if (pc < b->first) {
            hi = mid;
        } else if (pc >= b->end) {
            lo = mid + 1;
        } else {
            return cfg->rpo_index[mid] < 0 ? 0 : (int)ssa_block_weight(cfg, mid);
        }
    }
    return 0;
}

static void record_sites(Gen *g, InlinePlan *p, InlineFn *fn, int begin)
{
    CallSite *s;
    SsaFunc cfg;
    int ok = ssa_cfg_build(&cfg, g->im, begin, g->im->count);

    if (ok) {
        ssa_dom_compute(&cfg);
        ssa_loops_find(&cfg);
    }
    for (s = fn->calls; s != NULL; s = s->next_in_fn) {
        int pc = (int)s->call->value - 2;

        s->inline_score = -1;
        s->call->value = 0;
        if (pc < begin || pc >= g->im->count) {
            continue;
        }
        if (g->im->code[pc].op != OP_CALL) {
            s->inline_score = -2; /* known name called through an indirect instruction */
        } else {
            p->fn[s->callee->id].sites++;
            s->inline_score = ok ? weight(&cfg, pc) : 1;
        }
    }
    ssa_func_free(&cfg);
}

static void scan(Gen *g, InlinePlan *p, Obj *obj)
{
    InlineFn *fn = &p->fn[obj->id];
    int marker;
    int begin;
    int i;

    g->im->count = 0;
    begin = gen_raw_function(g, obj, &marker);
    fn->frame = g->frame;
    for (i = begin; i < g->im->count; i++) {
        const Insn *in = &g->im->code[i];

        fn->size += in->op != OP_LABEL;
        if (in->fixed || ssa_is_context(in->op)) {
            fn->context = 1;
            fn->refusal = "native context or inline assembly";
        } else if (in->op == OP_CALLI) {
            fn->indirect = 1;
            fn->refusal = "possible recursion through an indirect call";
        }
    }
    if (fn->calls != NULL) {
        record_sites(g, p, fn, begin);
    }
}

/* An indirect site or an unprototyped call cannot bind the declared parameters exactly.
 * Unknown indirect calls in a body may also be recursive. */
static const char *refusal(Gen *g, InlinePlan *p, const CallSite *s)
{
    const Obj *callee = s->callee;
    InlineFn *body = &p->fn[callee->id];

    if (!callee->is_defined || callee->body == NULL) {
        return "definition is unavailable";
    }
    if (callee->type->is_variadic || callee->is_interrupt || s->caller->is_interrupt) {
        return "variadic callee or interrupt handler";
    }
    if (!s->call->func_type->is_prototype || !type_compatible(callee->type, s->call->func_type) ||
        s->call->arg_count != callee->type->param_count) {
        return "incompatible or unprototyped call";
    }
    if (p->fn[s->caller->id].context) {
        return "the caller observes its machine context";
    }
    if (g->loop_stack != NULL) {
        return "loop-stack instrumentation requires the original body";
    }
    if (!body->examined) {
        body->examined = 1;
        body->refusal = path_refusal(p, callee->id);
    }
    return body->refusal;
}

/* Charge a candidate for forced descendants that will also be emitted in the copy. Stop
 * beyond the largest automatic size threshold, including on a cyclic path. */
#define TOO_LARGE 64
static int copy_cost(InlinePlan *p, InlineFn *fn, int depth)
{
    const CallSite *s;
    int cost = fn->size;

    if (fn->copy_cost != 0) {
        return fn->copy_cost;
    }
    if (depth >= 32 || cost <= 0 || cost >= TOO_LARGE || fn->frame > 64) {
        return TOO_LARGE;
    }
    fn->copy_cost = TOO_LARGE;
    for (s = fn->calls; s != NULL && cost < TOO_LARGE; s = s->next_in_fn) {
        if (s->inline_score >= 0 && s->callee->inline_policy == INLINE_ALWAYS) {
            cost += copy_cost(p, &p->fn[s->callee->id], depth + 1);
        }
    }
    fn->copy_cost = cost < TOO_LARGE ? cost : TOO_LARGE;
    return fn->copy_cost;
}

/* Score small callees by execution weight per emitted instruction, with extra room for
 * a source hint or a single direct use. The emitted out-of-line body is still counted. */
static int score(const InlineFn *body, InlinePolicy policy, int weight, int cost)
{
    int bonus = (body->sites == 1 ? 2 : 0) + (policy == INLINE_HINT ? 2 : 0);
    int limit = 10 + 5 * bonus + (weight > 1 ? 12 : 0);

    if (weight == 0 || cost > limit) {
        return 0;
    }
    return (weight < 64 ? weight : 64) * (2 + bonus) * 64 / cost + 1;
}

static void rank_sites(Gen *g, InlinePlan *p, InlineFn *fn)
{
    CallSite *s;

    for (s = fn->calls; s != NULL; s = s->next_in_fn) {
        InlinePolicy policy = s->callee->inline_policy;
        const char *why;
        int w = s->inline_score;

        if (w == -1) {
            continue;
        }
        s->inline_score = 0;
        if (policy == INLINE_NEVER || (!g->auto_inline && policy != INLINE_ALWAYS)) {
            continue;
        }
        why = w == -2 ? "indirect instruction at this call site" : refusal(g, p, s);
        if (policy == INLINE_ALWAYS && why != NULL) {
            diag_error(s->at->file, s->at->line, s->at->col,
                       "cannot __always_inline '%s': %s", s->callee->name, why);
        }
        if (why == NULL && policy == INLINE_ALWAYS) {
            s->call->value = 1;
        }
        s->inline_score = why == NULL && policy != INLINE_ALWAYS ?
                          score(&p->fn[s->callee->id], policy, w,
                                copy_cost(p, &p->fn[s->callee->id], 0)) : 0;
    }
}

static void choose(const InlinePlan *p, InlineFn *fn)
{
    int budget = 12 + fn->size / 8;

    for (;;) {
        CallSite *s;
        CallSite *best = NULL;

        for (s = fn->calls; s != NULL; s = s->next_in_fn) {
            if (s->inline_score > 0 && p->fn[s->callee->id].copy_cost <= budget &&
                (best == NULL || s->inline_score > best->inline_score)) {
                best = s;
            }
        }
        if (best == NULL) {
            return;
        }
        best->call->value = 1;
        best->inline_score = 0;
        budget -= p->fn[best->callee->id].copy_cost;
    }
}

void gen_inline_plan(Gen *g)
{
    InlinePlan p;
    CallSite *s;
    Obj *fn;
    int i;
    size_t n = (size_t)g->prog->next_id + 1;
    LoopStacks *loops = g->loop_stack;

    if (!enabled(g)) {
        return;
    }
    arena_init(&p.arena);
    p.fn = arena_alloc(&p.arena, n * sizeof *p.fn);
    p.work = arena_alloc(&p.arena, n * sizeof *p.work);
    p.visit = 0;
    for (s = g->prog->direct_calls; s != NULL; s = s->next) {
        if (s->caller != NULL) {
            s->next_in_fn = p.fn[s->caller->id].calls;
            p.fn[s->caller->id].calls = s;
        }
    }
    g->loop_stack = NULL;
    g->inline_scan = 1;
    for (fn = g->prog->objects; fn != NULL; fn = fn->next) {
        if (fn->is_function && fn->is_defined) {
            scan(g, &p, fn);
        }
    }
    g->inline_scan = 0;
    g->loop_stack = loops;
    for (fn = g->prog->objects; fn != NULL; fn = fn->next) {
        if (fn->is_function) {
            rank_sites(g, &p, &p.fn[fn->id]);
            choose(&p, &p.fn[fn->id]);
        }
    }
    g->fn = NULL;
    g->im->count = 0;
    g->im->sym_count = 0;
    for (i = 0; i <= g->prog->next_id; i++) {
        g->ids[i] = -1;
    }
    for (i = 0; i < HELPER_COUNT; i++) {
        g->helpers[i] = -1;
    }
    g->inline_planned = 1;
    arena_free(&p.arena);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
