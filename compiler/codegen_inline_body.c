/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include "diag.h"

#include <stdlib.h>

/* The caller has already pushed every argument (and any hidden record-result pointer).
 * The ordinary prologue consumes those words into distinct locations in the caller's frame.
 * A nested expansion cannot overwrite an enclosing binding: recursive callees are excluded. */
static void bind_locals(Gen *g, Obj *fn)
{
    const Obj *p;

    for (p = fn->locals; p != NULL; p = p->next) {
        int32_t offset = gen_frame_alloc(g, p->type->size);

        g->slots[p->id] = offset;
        if (gen_is_word_local(p)) {
            g->inline_slots = gen_grow(g->inline_slots, &g->inline_cap, g->inline_count + 1,
                                       sizeof *g->inline_slots);
            g->inline_slots[g->inline_count++] = offset;
        }
    }
    if (type_is_record(fn->type->base)) {
        g->ret_slot = gen_frame_alloc(g, 4);
    }
    gen_prologue_args(g, fn);
}

/* Goto label identities on the parsed function belong to its out-of-line definition.
 * Rebind them for this copy. Ordinary control-flow labels are fresh on every emission. */
static int *bind_labels(Gen *g, const Obj *fn)
{
    const Label *l;
    int *ids = NULL;
    int count = 0;
    int cap = 0;

    for (l = fn->labels; l != NULL; l = l->next) {
        ids = gen_grow(ids, &cap, count + 1, sizeof *ids);
        ids[count++] = g->ids[l->id];
        g->ids[l->id] = gen_new_label(g);
    }
    return ids;
}

static int frame_fits(const Gen *g, const Obj *callee)
{
    uint32_t bytes = g->frame;
    const Obj *p;

    for (p = callee->locals; p != NULL; p = p->next) {
        uint32_t n = p->type->size <= 0 ? 4u : ((uint32_t)p->type->size + 3u) & ~3u;

        if (bytes > IMAGE_LIMIT || n > IMAGE_LIMIT - bytes) {
            return 0;
        }
        bytes += n;
    }
    return bytes <= IMAGE_LIMIT - (type_is_record(callee->type->base) ? 4u : 0u);
}

void gen_inline_body(Gen *g, Obj *callee, const Node *site)
{
    Obj *caller = g->fn;
    int32_t ret = g->ret_slot;
    int exit = g->inline_exit;
    Switch *switches = g->switches;
    int switch_count = g->switch_count;
    int switch_cap = g->switch_cap;
    const Label *l;
    int *ids;
    int i = 0;
    const Insn *last;

    if (g->inline_depth >= 32 || g->inline_copies >= 1024 || !frame_fits(g, callee)) {
        if (callee->inline_policy == INLINE_ALWAYS) {
            const Token *at = site->tok;

            diag_error(at->file, at->line, at->col, "cannot __always_inline '%s': expansion limit",
                       callee->name);
        }
        gen_jump(g, OP_CALL, gen_obj_ref(g, callee));
        gen_set_effect(g, g->im->count - 1, gen_arg_words(callee), site->type->kind != TY_VOID);
        return;
    }
    g->inline_copies++;
    g->inline_depth++;
    g->inline_exit = gen_new_label(g);
    g->fn = callee;
    /* A caller may be evaluating a switch selector, with a pointer into its switch table. */
    g->switches = NULL;
    g->switch_count = 0;
    g->switch_cap = 0;
    ids = bind_labels(g, callee);
    bind_locals(g, callee);
    gen_stmt(g, callee->body);
    last = &g->im->code[g->im->count - 1];
    if (last->op != OP_JMP || last->ref != g->inline_exit) {
        gen_return(g, NULL);
    }
    gen_label(g, g->inline_exit);
    free(g->switches);
    g->switches = switches;
    g->switch_count = switch_count;
    g->switch_cap = switch_cap;
    for (l = callee->labels; l != NULL; l = l->next) {
        g->ids[l->id] = ids[i++];
    }
    free(ids);
    g->fn = caller;
    g->ret_slot = ret;
    g->inline_exit = exit;
    g->inline_depth--;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
