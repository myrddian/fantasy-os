/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gen.h"

#include <stdlib.h>
#include <string.h>

/* Static data (initialized words or BSS) and the internal helper routines
 * (spec/abi/c-calling-v1.md#program-memory-layout). */

typedef struct DataImage {
    uint32_t *words;
    int *refs; /* image id of a relocated word, or -1 */
    int count;
} DataImage;

static void put_bytes(DataImage *d, int offset, uint32_t value, int size)
{
    int k;

    for (k = 0; k < size; k++) {
        int at = offset + k;
        uint32_t shift = (uint32_t)(at % 4) * 8u;

        d->refs[at / 4] = -1;
        d->words[at / 4] &= ~(0xFFu << shift);
        d->words[at / 4] |= ((value >> (8 * k)) & 0xFFu) << shift;
    }
}

static void put_item(Gen *g, DataImage *d, const InitItem *item)
{
    Obj *sym = NULL;
    long offset = 0;
    int k;

    if (item->bytes != NULL) {
        for (k = 0; k < item->len; k++) {
            put_bytes(d, item->offset + k, (unsigned char)item->bytes[k], 1);
        }
        return;
    }
    if (type_is_record(item->type) || !const_eval_reloc(item->expr, &sym, &offset)) {
        gen_internal_error(item->expr, "a non-constant static initializer");
        return;
    }
    if (sym == NULL) {
        put_bytes(d, item->offset, (uint32_t)offset, item->type->size);
        return;
    }
    if (item->type->size != 4 || item->offset % 4 != 0) {
        gen_internal_error(item->expr, "an address in a narrow static initializer");
        return;
    }
    d->words[item->offset / 4] = (uint32_t)offset;
    d->refs[item->offset / 4] = gen_obj_ref(g, sym);
}

static void gen_data(Gen *g, Obj *obj, int id)
{
    DataImage d;
    const InitItem *item;
    int i;

    d.count = (obj->type->size + 3) / 4;
    if (d.count == 0) {
        d.count = 1;
    }
    d.words = malloc((size_t)d.count * sizeof *d.words);
    d.refs = malloc((size_t)d.count * sizeof *d.refs);
    if (d.words == NULL || d.refs == NULL) {
        abort();
    }
    memset(d.words, 0, (size_t)d.count * sizeof *d.words);
    for (i = 0; i < d.count; i++) {
        d.refs[i] = -1;
    }
    for (item = obj->init.items; item != NULL; item = item->next) {
        put_item(g, &d, item);
    }
    gen_label(g, id);
    for (i = 0; i < d.count; i++) {
        if (d.refs[i] >= 0) {
            emit_ref(g->im, OP_WORD, d.refs[i], d.words[i]);
        } else {
            gen_imm(g, OP_WORD, d.words[i]);
        }
    }
    free(d.words);
    free(d.refs);
}

static void gen_static_object(Gen *g, Obj *obj)
{
    int id = gen_obj_ref(g, obj);

    if (obj->init.items == NULL) {
        image_reserve_bss(g->im, id, (uint32_t)(obj->type->size > 0 ? obj->type->size : 4));
        return;
    }
    gen_data(g, obj, id);
}

/* Emits every named static object, then every anonymous one that code or data refers to,
 * repeating until the set is closed, since data can refer to further anonymous objects.
 * Anonymous objects nothing refers to (copies from re-parsed initializers, or used only
 * inside sizeof) are left out. Runs after the functions, so their references are known. */
void gen_static_objects(Gen *g)
{
    char *done = malloc((size_t)g->prog->next_id + 1u);
    int changed = 1;
    Obj *obj;

    if (done == NULL) {
        abort();
    }
    memset(done, 0, (size_t)g->prog->next_id + 1u);
    while (changed) {
        changed = 0;
        for (obj = g->prog->objects; obj != NULL; obj = obj->next) {
            if (obj->is_function || !obj->is_defined || obj->is_device || done[obj->id] ||
                (obj->name == NULL && g->ids[obj->id] < 0)) {
                continue;
            }
            done[obj->id] = 1;
            changed = 1;
            gen_static_object(g, obj);
        }
    }
    free(done);
}

/* dst src n -> dst, copying units of size unit from the highest one down. */
static void gen_copy_helper(Gen *g, int id, uint32_t unit, Op load, Op store)
{
    int loop = gen_new_label(g);
    int done = gen_new_label(g);

    gen_label(g, id);
    gen_debug_enter(g, 0);
    gen_label(g, loop);
    gen_op(g, OP_DUP);
    gen_jump(g, OP_JZ, done);
    gen_imm(g, OP_LIT, unit);
    gen_op(g, OP_SUB);
    gen_op(g, OP_OVER);
    gen_op(g, OP_OVER);
    gen_op(g, OP_ADD);
    gen_op(g, load);
    gen_imm(g, OP_PICK, 3);
    gen_imm(g, OP_PICK, 2);
    gen_op(g, OP_ADD);
    gen_op(g, store);
    gen_jump(g, OP_JMP, loop);
    gen_label(g, done);
    gen_op(g, OP_DROP);
    gen_op(g, OP_DROP);
    gen_debug_exit(g, OP_RET);
}

/* dst n -> (nothing), clearing words from the highest one down. */
static void gen_zero_helper(Gen *g, int id)
{
    int loop = gen_new_label(g);
    int done = gen_new_label(g);

    gen_label(g, id);
    gen_debug_enter(g, 0);
    gen_label(g, loop);
    gen_op(g, OP_DUP);
    gen_jump(g, OP_JZ, done);
    gen_imm(g, OP_LIT, 4);
    gen_op(g, OP_SUB);
    gen_imm(g, OP_LIT, 0);
    gen_imm(g, OP_PICK, 2);
    gen_imm(g, OP_PICK, 2);
    gen_op(g, OP_ADD);
    gen_op(g, OP_STORE);
    gen_jump(g, OP_JMP, loop);
    gen_label(g, done);
    gen_op(g, OP_DROP);
    gen_op(g, OP_DROP);
    gen_debug_exit(g, OP_RET);
}

void gen_helpers(Gen *g)
{
    if (g->helpers[HELPER_COPY4] >= 0) {
        gen_copy_helper(g, g->helpers[HELPER_COPY4], 4, OP_LOAD, OP_STORE);
    }
    if (g->helpers[HELPER_COPY1] >= 0) {
        gen_copy_helper(g, g->helpers[HELPER_COPY1], 1, OP_LOADB, OP_STOREB);
    }
    if (g->helpers[HELPER_ZERO4] >= 0) {
        gen_zero_helper(g, g->helpers[HELPER_ZERO4]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
