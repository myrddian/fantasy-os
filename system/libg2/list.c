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

/* What the measuring walk has counted. Surfaces are told apart as g2_part_surface tells them,
 * so the measure and the part agree on the slots a list takes. */
typedef struct {
    G2Fit fit;
    uint32_t keys_kept;
    G2SurfaceKey keys[GFX2_OWNER_SURFACES];
} Measure;

/* What the emitting walk has appended, and the measure it may not pass. */
typedef struct {
    G2Fit limit;
    uint32_t commands, transfers;
} Emitted;

/* A visit returns OK to go on; anything else ends the walk with that status. */
typedef Cons32DeviceStatus (*Visit)(const G2Emit *emit, void *context);

Cons32DeviceStatus g2_list_init(Cons32G2List *list)
{
    if (!g2_word_buffer(list, sizeof(*list))) {
        return CONS32_DEVICE_INVALID;
    }
    memset(list->lib, 0, sizeof(list->lib));
    return CONS32_DEVICE_OK;
}

/* The nodes alone, before any command is emitted, so a cyclic or broken list costs one cheap
 * walk and not 16,384 emits. A node is a whole word-aligned command in RAM: `limit` is RAM_SIZE
 * less a command. */
static bool nodes_valid(const Cons32G2List *list, uint32_t limit)
{
    uint32_t nodes = 0;

    for (const Cons32G2Cmd *cmd = list->first; cmd != NULL; cmd = cmd->next) {
        uint32_t address = (uint32_t)cmd;
        if (nodes++ == G2_WALK_LIMIT || (address & 3u) != 0 || address > limit) {
            return false;
        }
    }
    return true;
}

/* Emits every command in order and hands each one that has transfers to `visit`. Every node is
 * a whole word-aligned command in RAM, and there are at most G2_WALK_LIMIT of them, else the walk
 * is INVALID: each walk checks this itself, so a list changed between the measure and the emit
 * still ends. RAM_SIZE is read once for the walk. */
static Cons32DeviceStatus walk(const Cons32G2List *list, Visit visit, void *context)
{
    uint32_t limit = *CONS32_RAM_SIZE - sizeof(Cons32G2Cmd);
    uint32_t nodes = 0;
    G2Clip clip;
    G2Emit emit;

    g2_emit_begin(&clip);
    for (const Cons32G2Cmd *cmd = list->first; cmd != NULL; cmd = cmd->next) {
        uint32_t address = (uint32_t)cmd;
        if (nodes++ == G2_WALK_LIMIT || (address & 3u) != 0 || address > limit) {
            return CONS32_DEVICE_INVALID;
        }
        if ((cmd->mode & CONS32_G2_HIDE) != 0) {
            continue; /* as g2_emit would say, without the call */
        }
        Cons32DeviceStatus status = g2_emit(cmd, &clip, &emit);
        if (status == CONS32_DEVICE_OK && emit.count != 0) {
            status = visit(&emit, context);
        }
        if (status != CONS32_DEVICE_OK) {
            return status;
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
    if (operand->word3 == 0) {
        return;
    }
    G2SurfaceKey key = {operand->base, operand->width | operand->height << 16, operand->stride,
                        operand->word3};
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

static Cons32DeviceStatus measure(const G2Emit *emit, void *context)
{
    Measure *m = context;

    m->fit.commands++;
    for (uint32_t i = 0; i < emit->count; i++) {
        key_count(m, &emit->source[i]);
        key_count(m, &emit->destination[i]);
        m->fit.transfers++;
        m->fit.cost = saturating_add(m->fit.cost, emit->charge[i]);
    }
    return CONS32_DEVICE_OK;
}

/* The cost counts the frame's fixed part, as g2_part_fits does. A list that breaks a rule is
 * INVALID before one that does not fit is NO_SPACE: the walk counts to the end. */
Cons32DeviceStatus g2_list_fit(const Cons32G2List *list, G2Fit *out)
{
    Measure m;

    if (!g2_word_buffer(list, sizeof(*list)) ||
        !nodes_valid(list, *CONS32_RAM_SIZE - sizeof(Cons32G2Cmd))) {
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

/* A command whose transfers would pass what the measure counted ends the walk: the list
 * changed during the submit. */
static Cons32DeviceStatus append(const G2Emit *emit, void *context)
{
    Emitted *e = context;

    if (e->commands == e->limit.commands || e->transfers + emit->count > e->limit.transfers) {
        return CONS32_DEVICE_INVALID;
    }
    for (uint32_t i = 0; i < emit->count; i++) {
        Gfx2Transfer t = emit->transfer[i];
        t.source = operand_slot(&emit->source[i]);
        t.destination = operand_slot(&emit->destination[i]);
        g2_part_append(&t, emit->charge[i]);
    }
    e->transfers += emit->count;
    e->commands++;
    return CONS32_DEVICE_OK;
}

/* OK only when the walk ends and appended exactly what `fit` measured; otherwise INVALID (or
 * the emit's own status), and the part must not be committed. */
Cons32DeviceStatus g2_list_emit(const Cons32G2List *list, const G2Fit *fit)
{
    Emitted e;

    memset(&e, 0, sizeof(e));
    e.limit = *fit;
    Cons32DeviceStatus status = walk(list, append, &e);
    if (status == CONS32_DEVICE_OK &&
        (e.commands != fit->commands || e.transfers != fit->transfers)) {
        status = CONS32_DEVICE_INVALID;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
