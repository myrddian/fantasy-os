/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* Passes (spec/abi/libg2-v1.md#passes, design ruling V4). One device frame of the library holds
 * 223 transfers, 13 surfaces and 8,000,000 edges. A pass ends where the next command's
 * transfers, surfaces or cost would not fit; commands are never split and never reordered. The
 * walk emits each command once: the first pass goes straight into the part it is committed
 * from, and the later ones are only counted, with a mark where each starts. */

void g2_pass_reset(G2PassHead *head)
{
    head->count = 0;
    head->surfaces = 0;
    head->cost = G2_FRAME_FIXED;
}

static uint32_t saturating_add(uint32_t a, uint32_t b)
{
    return a > 0xffffffffu - b ? 0xffffffffu : a + b;
}

/* The slot of an operand: a fixed slot, or the surface slot the pass gives it, the keys from
 * `head->surfaces` to `*kept` being the command's new ones; 0 when no slot is left. */
static uint32_t operand_slot(G2PassHead *head, uint32_t *kept, const G2Operand *operand)
{
    if (operand->word3 == 0) {
        return operand->slot;
    }
    G2SurfaceKey key = {operand->base, operand->width | operand->height << 16, operand->stride,
                        operand->word3};
    for (uint32_t i = 0; i < *kept; i++) {
        if (memcmp(&head->keys[i], &key, sizeof(key)) == 0) {
            return GFX2_SLOT_OWNER_SURFACES + i;
        }
    }
    if (*kept == GFX2_OWNER_SURFACES) {
        return 0;
    }
    head->keys[*kept] = key;
    return GFX2_SLOT_OWNER_SURFACES + (*kept)++;
}

/* The command's keys are added past head->surfaces and kept only when the command fits. */
bool g2_pass_take(G2PassHead *head, G2Part *store, const G2Emit *emit, uint32_t node)
{
    uint32_t kept = head->surfaces;
    uint32_t cost = head->cost;
    uint32_t source[G2_CMD_TRANSFERS], destination[G2_CMD_TRANSFERS];

    if (head->count + emit->count > G2_PASS_TRANSFERS) {
        return false;
    }
    for (uint32_t i = 0; i < emit->count; i++) {
        source[i] = operand_slot(head, &kept, &emit->source[i]);
        destination[i] = operand_slot(head, &kept, &emit->destination[i]);
        cost = saturating_add(cost, emit->charge[i]);
        if (source[i] == 0 && emit->source[i].word3 != 0) {
            return false;
        }
        if (destination[i] == 0) {
            return false;
        }
    }
    if (cost > GFX2_PART_COST) {
        return false;
    }
    for (uint32_t i = 0; store != NULL && i < emit->count; i++) {
        Gfx2Transfer t = emit->transfer[i];
        t.source = source[i];
        t.destination = destination[i];
        g2_part_put(store, head->count + i, &t);
        store->node[head->count + i] = (uint16_t)node;
    }
    head->surfaces = kept;
    head->cost = cost;
    head->count += emit->count;
    return true;
}

/* Until g2_plan_end a mark's `nodes` is the index of its first node. */
static void mark_set(G2PassMark *mark, const Cons32G2Cmd *first, uint32_t index,
                     const G2Clip *clip)
{
    mark->first = first;
    mark->clip = *clip;
    mark->index = index;
    mark->nodes = index;
    mark->commands = 0;
    mark->transfers = 0;
}

void g2_plan_begin(G2Plan *plan, const Cons32G2List *list, G2Part *store, const G2Clip *clip)
{
    plan->passes = 1;
    plan->commands = 0;
    plan->transfers = 0;
    plan->cost = 0;
    plan->store = store;
    plan->open = store != NULL ? &store->head : &plan->head;
    g2_pass_reset(plan->open);
    mark_set(&plan->mark[0], list->first, 0, clip);
}

/* Past G2_PASS_LIMIT passes the walk goes on only to check the commands, so a list that breaks
 * a rule is INVALID before one that does not fit is NO_SPACE. */
Cons32DeviceStatus g2_plan_take(G2Plan *plan, const Cons32G2Cmd *cmd, uint32_t index,
                                const G2Clip *clip, const G2Emit *emit)
{
    if (plan->passes > G2_PASS_LIMIT) {
        return CONS32_DEVICE_OK;
    }
    G2PassMark *mark = &plan->mark[plan->passes - 1u];
    bool stored = plan->open != &plan->head;
    if (!g2_pass_take(plan->open, stored ? plan->store : NULL, emit, index)) {
        bool empty = plan->open->count == 0;
        plan->cost = saturating_add(plan->cost, plan->open->cost);
        if (empty || plan->passes == G2_PASS_LIMIT) {
            plan->passes = G2_PASS_LIMIT + 1u;
            return CONS32_DEVICE_OK;
        }
        mark = &plan->mark[plan->passes++];
        mark_set(mark, cmd, index, clip);
        plan->open = &plan->head;
        g2_pass_reset(plan->open);
        if (!g2_pass_take(plan->open, NULL, emit, index)) {
            plan->passes = G2_PASS_LIMIT + 1u; /* the command does not fit an empty pass */
            return CONS32_DEVICE_OK;
        }
    }
    mark->commands++;
    mark->transfers += emit->count;
    plan->commands++;
    plan->transfers += emit->count;
    return CONS32_DEVICE_OK;
}

/* Each mark's first node index becomes the nodes its pass takes, up to the next mark's or the
 * list's `nodes`. */
void g2_plan_end(G2Plan *plan, uint32_t nodes)
{
    if (plan->passes > G2_PASS_LIMIT) {
        return;
    }
    plan->cost = saturating_add(plan->cost, plan->open->cost);
    for (uint32_t p = 0; p < plan->passes; p++) {
        uint32_t end = p + 1u < plan->passes ? plan->mark[p + 1u].nodes : nodes;
        plan->mark[p].nodes = end - plan->mark[p].nodes;
    }
}

/* The measure reads no device word: it needs the caller's session only for its raster mode. */
Cons32DeviceStatus g2_list_measure(const Cons32G2List *list, Cons32G2Measure *out)
{
    G2Plan plan;
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (!g2_state.open || g2_state.owner != TaskId() || !g2_word_buffer(out, sizeof(*out))) {
        status = CONS32_DEVICE_INVALID;
    }
    if (status == CONS32_DEVICE_OK) {
        g2_state.measuring = true;
        status = g2_list_plan(list, NULL, &plan);
        g2_state.measuring = false;
    }
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    out->passes = plan.passes;
    out->commands = plan.commands;
    out->transfers = plan.transfers;
    out->cost = plan.cost;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
