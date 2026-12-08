/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "codegen.h"

#include "diag.h"
#include "gen.h"

#include <stdlib.h>
#include <string.h>

/* The code generator driver: symbols, frames, the startup code, functions and the link check
 * (spec/abi/c-calling-v1.md). */

void *gen_grow(void *data, int *cap, int need, size_t size)
{
    int next = *cap == 0 ? 16 : *cap;

    if (need <= *cap) {
        return data;
    }
    while (next < need) {
        next *= 2;
    }
    data = realloc(data, (size_t)next * size);
    if (data == NULL) {
        abort();
    }
    *cap = next;
    return data;
}

void gen_op(Gen *g, Op op)
{
    emit_op(g->im, op);
}

void gen_imm(Gen *g, Op op, uint32_t v)
{
    emit_imm(g->im, op, v);
}

void gen_jump(Gen *g, Op op, int id)
{
    emit_ref(g->im, op, id, 0);
}

int gen_new_label(Gen *g)
{
    return image_new_id(g->im);
}

void gen_label(Gen *g, int id)
{
    emit_label(g->im, id);
}

void gen_internal_error(const Node *n, const char *what)
{
    const Token *t = n != NULL ? n->tok : NULL;

    diag_error(t != NULL ? t->file : NULL, t != NULL ? t->line : 0, t != NULL ? t->col : 0,
               "cannot generate code for %s", what);
}

int gen_spine_push(Gen *g, Node *n)
{
    g->spine = gen_grow(g->spine, &g->spine_cap, g->spine_len + 1, sizeof *g->spine);
    g->spine[g->spine_len] = n;
    g->spine_len++;
    return g->spine_len - 1;
}

int32_t gen_frame_alloc(Gen *g, int size)
{
    uint32_t bytes = size <= 0 ? 4u : ((uint32_t)size + 3u) & ~3u;

    g->frame += bytes;
    return -(int32_t)g->frame;
}

int32_t gen_slot(Gen *g, const Obj *obj)
{
    return g->slots[obj->id];
}

int gen_raw_function(Gen *g, Obj *fn, int *marker)
{
    Obj *local;
    const Insn *last;
    int enter;
    *marker = -1;
    g->inline_copies = 0;
    g->inline_count = 0;

    g->fn = fn;
    g->frame = 0;
    if (g->loop_stack != NULL) {
        g->loop_stack->function_begin = g->im->count;
        g->loop_stack->function_first = g->loop_stack->count;
        g->loop_stack->raw_native = 0;
    }
    for (local = fn->locals; local != NULL; local = local->next) {
        g->slots[local->id] = gen_frame_alloc(g, local->type->size);
    }
    if (type_is_record(fn->type->base)) {
        g->ret_slot = gen_frame_alloc(g, 4);
    }
    if (fn->type->is_variadic) {
        g->va_slot = gen_frame_alloc(g, 4);
        g->count_slot = gen_frame_alloc(g, 4);
    }
    gen_label(g, gen_obj_ref(g, fn));
    enter = emit_imm(g->im, OP_ENTER, 0);
    gen_prologue_args(g, fn);
    if (g->stack_locals) {
        *marker = gen_new_label(g); /* keeps the peephole pass out of the prologue */
        gen_label(g, *marker);
    }
    gen_stmt(g, fn->body);
    last = &g->im->code[g->im->count - 1];
    if ((last->op != OP_RET && last->op != OP_IRET) || last->fixed) {
        gen_return(g, NULL); /* the end of the body is reachable */
    }
    g->im->code[enter].imm = g->frame;
    return enter;
}

static void gen_function(Gen *g, Obj *fn)
{
    int marker;
    int enter = gen_raw_function(g, fn, &marker);

    if (!gen_ssa_function(g, enter, marker) && !gen_stack_locals(g, enter, marker) &&
        g->frameless_leaves) {
        gen_omit_leaf_frame(g, enter);
    }
    if (g->loop_stack != NULL) {
        loop_stack_end_function(g->loop_stack, g->im->count);
    }
    g->fn = NULL;
}

static int is_layout_name(const char *name)
{
    return name != NULL && (strcmp(name, "__bss_start") == 0 || strcmp(name, "__bss_end") == 0 ||
                            strcmp(name, "__heap_start") == 0);
}

/* Reports every used object or function that no input defines. An object (-c) leaves its
 * external references undefined for the linker or loader. */
static void check_links(Gen *g)
{
    Obj *obj;

    for (obj = g->prog->objects; obj != NULL; obj = obj->next) {
        if (!obj->is_used || obj->is_defined || (!obj->is_function && is_layout_name(obj->name)) ||
            (obj->is_function && gen_is_hook(obj->name)) ||
            (g->object && obj->linkage == LINK_EXTERNAL)) {
            continue;
        }
        diag_error(obj->tok->file, obj->tok->line, obj->tok->col, "undefined reference to '%s'",
                   obj->name != NULL ? obj->name : "?");
    }
}

static void place_layout_names(Gen *g)
{
    Obj *obj;

    for (obj = g->prog->objects; obj != NULL; obj = obj->next) {
        uint32_t addr;

        if (obj->is_defined || obj->is_function || !is_layout_name(obj->name)) {
            continue;
        }
        addr = g->im->bss_start;
        if (strcmp(obj->name, "__bss_end") == 0) {
            addr = g->im->bss_end;
        } else if (strcmp(obj->name, "__heap_start") == 0) {
            addr = g->im->heap_start;
        }
        image_place(g->im, gen_obj_ref(g, obj), addr);
    }
}

/* Every operand must name a placed symbol, or in an object a named one the linker resolves:
 * anything else is a code generator bug, which would otherwise resolve silently to address 0. */
static void check_placed(Gen *g)
{
    const Image *im = g->im;
    int i;

    for (i = 0; i < im->count; i++) {
        const Insn *in = &im->code[i];

        if (in->kind == OPND_REF && !im->syms[in->ref].placed &&
            !(g->object && im->syms[in->ref].name != NULL)) {
            diag_error(NULL, 0, 0, "internal error: symbol %s is referenced but never placed",
                       im->syms[in->ref].name != NULL ? im->syms[in->ref].name : "(label)");
            return;
        }
    }
}

static void gen_program(Gen *g)
{
    Obj *obj;

    if (g->object) {
        gen_entry(g);
    } else {
        gen_startup(g);
    }
    for (obj = g->prog->objects; obj != NULL; obj = obj->next) {
        if (obj->is_function && obj->is_defined) {
            gen_function(g, obj);
        }
    }
    gen_hooks(g);
    gen_helpers(g);
    gen_static_objects(g);
}

static void finish_image(Gen *g)
{
    ImageLayout layout = image_layout(g->im, g->object);

    if (layout == IMAGE_TOO_LARGE) {
        diag_error(NULL, 0, 0, "program does not fit below address 0x0FE00000");
        return;
    }
    if (layout == IMAGE_BAD_FORM) {
        diag_error(NULL, 0, 0, "operand does not fit the requested native form or target");
        return;
    }
    if (!g->object) {
        place_layout_names(g);
    }
    check_placed(g);
}

int codegen(Program *p, Image *out, int object, int no_start, int keep_frames, int frameless_leaves,
            int inline_static_leaves, int verify_loop_stacks, int cache_loop_locals, int stack_locals,
            int value_reuse, int ssa)
{
    Gen g;
    LoopStacks loops;
    int i;

    memset(&g, 0, sizeof g);
    g.prog = p;
    g.im = out;
    g.object = object;
    g.no_start = no_start;
    g.keep_frames = keep_frames;
    g.frameless_leaves = frameless_leaves && !keep_frames;
    g.inline_static_leaves = inline_static_leaves & CODEGEN_INLINE_LEAVES;
    g.auto_inline = inline_static_leaves & CODEGEN_AUTO_INLINE;
    g.stack_locals = stack_locals && !verify_loop_stacks && !cache_loop_locals;
    g.value_reuse = value_reuse;
    g.ssa = ssa;
    if (verify_loop_stacks || cache_loop_locals) {
        memset(&loops, 0, sizeof loops);
        loops.active = -1;
        g.loop_stack = &loops;
    }
    g.ids = malloc(sizeof *g.ids * (size_t)(p->next_id + 1));
    g.slots = malloc(sizeof *g.slots * (size_t)(p->next_id + 1));
    if (g.ids == NULL || g.slots == NULL) {
        abort();
    }
    memset(g.slots, 0, sizeof *g.slots * (size_t)(p->next_id + 1));
    for (i = 0; i <= p->next_id; i++) {
        g.ids[i] = -1;
    }
    for (i = 0; i < HELPER_COUNT; i++) {
        g.helpers[i] = -1;
    }
    gen_inline_plan(&g);
    check_links(&g);
    if (diag_count() == 0) {
        gen_program(&g);
        gen_ssa_report(&g);
        if (verify_loop_stacks) {
            gen_loop_stack_report(&g);
        }
        if (cache_loop_locals && loops.count > 0) {
            gen_loop_stack_cache(&g);
        } else {
            peephole(out, NULL);
        }
        if (g.loop_stack != NULL) {
            free(loops.regions);
        }
    }
    if (diag_count() == 0) {
        finish_image(&g);
    }
    free(g.ids);
    free(g.slots);
    free(g.inline_slots);
    free(g.jumps);
    free(g.switches);
    free(g.spine);
    free(g.stack_labels);
    return diag_count();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
