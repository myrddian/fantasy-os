/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The draw list's walk (spec/abi/libg2-v1.md#the-draw-list). The list is the program's memory
 * and the library keeps no copy of it: each submit walks it twice, once to measure and check it,
 * touching no device word, and once to emit it into the owner part. */

typedef struct {
    uint32_t base, size, stride, word3;
} SurfaceKey;

/* What the measuring walk has counted. Surfaces are told apart as g2_part_surface tells them,
 * so the measure and the part agree on the slots a list takes. */
typedef struct {
    G2Fit fit;
    uint32_t keys_kept;
    SurfaceKey keys[GFX2_OWNER_SURFACES];
} Measure;

typedef void (*Visit)(const G2Emit *emit, void *context);

Cons32DeviceStatus g2_list_init(Cons32G2List *list)
{
    if (!g2_word_buffer(list, sizeof(*list))) {
        return CONS32_DEVICE_INVALID;
    }
    memset(list->lib, 0, sizeof(list->lib));
    return CONS32_DEVICE_OK;
}

/* Every node is a whole command in RAM, and there are at most G2_WALK_LIMIT of them. */
static bool nodes_valid(const Cons32G2List *list)
{
    const Cons32G2Cmd *cmd = list->first;

    for (uint32_t nodes = 0; cmd != NULL; nodes++) {
        if (nodes == G2_WALK_LIMIT || !g2_word_buffer(cmd, sizeof(*cmd))) {
            return false;
        }
        cmd = cmd->next;
    }
    return true;
}

/* Emits every command in order and hands each one that has transfers to `visit`. */
static Cons32DeviceStatus walk(const Cons32G2List *list, Visit visit, void *context)
{
    G2Clip clip;
    G2Emit emit;

    g2_emit_begin(&clip);
    for (const Cons32G2Cmd *cmd = list->first; cmd != NULL; cmd = cmd->next) {
        Cons32DeviceStatus status = g2_emit(cmd, &clip, &emit);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        if (emit.count != 0) {
            visit(&emit, context);
        }
    }
    return CONS32_DEVICE_OK;
}

static uint32_t saturating_add(uint32_t a, uint32_t b)
{
    return a > 0xffffffffu - b ? 0xffffffffu : a + b;
}

static void key_count(Measure *m, const G2Operand *operand)
{
    SurfaceKey key = {operand->base, operand->width | operand->height << 16, operand->stride,
                      operand->word3};

    if (operand->word3 == 0) {
        return;
    }
    for (uint32_t i = 0; i < m->keys_kept; i++) {
        if (memcmp(&m->keys[i], &key, sizeof(key)) == 0) {
            return;
        }
    }
    if (m->keys_kept < GFX2_OWNER_SURFACES) {
        m->keys[m->keys_kept++] = key;
    }
    m->fit.surfaces++;
}

static void measure(const G2Emit *emit, void *context)
{
    Measure *m = context;

    m->fit.commands++;
    for (uint32_t i = 0; i < emit->count; i++) {
        key_count(m, &emit->source[i]);
        key_count(m, &emit->destination[i]);
        m->fit.transfers++;
        m->fit.cost = saturating_add(m->fit.cost, gfx2_charge(&emit->transfer[i]));
    }
}

/* The cost counts the frame's fixed part, as g2_part_fits does. */
Cons32DeviceStatus g2_list_fit(const Cons32G2List *list, G2Fit *out)
{
    Measure m;

    if (!g2_word_buffer(list, sizeof(*list)) || !nodes_valid(list)) {
        return CONS32_DEVICE_INVALID;
    }
    memset(&m, 0, sizeof(m));
    m.fit.cost = G2_FRAME_FIXED;
    Cons32DeviceStatus status = walk(list, measure, &m);
    *out = m.fit;
    if (status == CONS32_DEVICE_OK &&
        (m.fit.transfers > G2_PASS_TRANSFERS || m.fit.surfaces > GFX2_OWNER_SURFACES ||
         m.fit.cost > GFX2_PART_COST)) {
        status = CONS32_DEVICE_NO_SPACE;
    }
    return status;
}

static uint32_t operand_slot(const G2Operand *operand)
{
    if (operand->word3 == 0) {
        return operand->slot;
    }
    return g2_part_surface(operand->base, operand->width, operand->height, operand->stride,
                           operand->word3);
}

/* A list that g2_list_fit accepted gets every surface slot it asks for. */
static void append(const G2Emit *emit, void *context)
{
    uint32_t *commands = context;

    for (uint32_t i = 0; i < emit->count; i++) {
        Gfx2Transfer t = emit->transfer[i];
        t.source = operand_slot(&emit->source[i]);
        t.destination = operand_slot(&emit->destination[i]);
        g2_part_add(&t);
    }
    (*commands)++;
}

uint32_t g2_list_emit(const Cons32G2List *list)
{
    uint32_t commands = 0;

    (void)walk(list, append, &commands);
    return commands;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
