/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>
#include <string.h>

/* The scene part as it is written (spec/abi/libgfx-v3-frames.md#the-working-set): list words 513
 * to 1,022 behind the disarmed scene gate, transfer descriptors in slots 166 to 191 and surfaces
 * in slots 16 to 31. The writer counts what the part decodes and bounds what it costs, so that a
 * part the driver commits stays inside half of the command cap and of FRAME_COST_MAX, and a
 * commit of both parts cannot be refused for its size. */

/* What every frame costs before its commands: FRAME_BASE, L_FRAME, the gates, JUMPs and END. */
#define FRAME_FIXED (64u + 4096u + 8u)
#define VRAM_SURFACES 3u /* slots 17 to 19 */
#define SURFACE_VALID 0x80000000u

/* What slots 16 to 31 hold, so that a surface which has not changed costs no bus write. */
static uint32_t held[16][4];

void gfx2_scene_surfaces_reset(void)
{
    memset(held, 0, sizeof(held));
}

void gfx2_part_begin(Gfx2Part *part)
{
    memset(part, 0, sizeof(*part));
    part->word = GFX2_SCENE_FIRST;
    part->bands = 1;
}

static void emit(Gfx2Part *part, uint32_t word)
{
    if (part->word > GFX2_PART_LAST) {
        part->full = true;
        return;
    }
    CONS32_GFX2_LIST[part->word++] = word;
}

/* A command's header, with a bound of the edges one execution costs. */
void gfx2_part_command(Gfx2Part *part, uint32_t header, uint32_t cost)
{
    emit(part, header);
    if (part->banded) {
        part->body++;
        part->band_cost += cost;
    } else {
        part->once++;
        part->cost += cost;
    }
}

void gfx2_part_argument(Gfx2Part *part, uint32_t value)
{
    emit(part, value);
}

/* A transfer before the bands: its descriptor in the next scene transfer slot and its command. */
void gfx2_part_transfer(Gfx2Part *part, const Gfx2Transfer *t)
{
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {t->source, t->destination, t->src_xy, t->dst_xy, 0,
                                              0, t->size, t->color, t->mode, t->end_xy};
    uint32_t slot = GFX2_SLOT_SCENE_TRANSFERS + part->transfers;

    if (part->transfers == GFX2_SCENE_TRANSFERS) {
        part->full = true;
        return;
    }
    gfx2_slot_write(slot, words);
    part->transfers++;
    gfx2_part_command(part, t->op << 24 | slot, gfx2_charge(t));
}

void gfx2_scene_surface(Gfx2Part *part, uint32_t slot, uint32_t base, uint32_t size,
                        uint32_t stride, uint32_t word3)
{
    uint32_t words[CONS32_GFX2_SLOT_WORDS] = {base, size, stride, word3};
    uint32_t *now = held[slot - GFX2_SLOT_SCENE_SURFACES];

    part->surfaces |= 1u << (slot - GFX2_SLOT_SCENE_SURFACES);
    if (now[0] != base || now[1] != size || now[2] != stride || now[3] != word3) {
        gfx2_slot_write(slot, words);
        now[0] = base;
        now[1] = size;
        now[2] = stride;
        now[3] = word3;
    }
}

static void withdraw(uint32_t slot)
{
    uint32_t *now = held[slot - GFX2_SLOT_SCENE_SURFACES];

    if ((now[3] & SURFACE_VALID) != 0) {
        CONS32_GFX2_SLOT(slot)[3] = 0;
        now[3] = 0;
    }
}

/* The stores and scene staging are named only by the frame that copies from them: a set's
 * reference mask is taken from every valid surface, so one left valid would lock its store
 * against uploads for as long as any later frame was in flight. The batch calls this when it
 * takes the owner part, which is when the scene's frame has started. A lessee's are its own. */
void gfx2_scene_withdraw(void)
{
    if (SceneLessee() != 0) {
        return;
    }
    for (uint32_t i = 0; i < VRAM_SURFACES; i++) {
        withdraw(GFX2_SCENE_TILE_STORE + i);
    }
}

/* Closes the part with JUMP 1023 and withdraws the VRAM surfaces it does not name. False when
 * the part ran out of words or slots, or would pass half of a frame's caps: the gate and the
 * JUMP are decoded too. */
bool gfx2_part_end(Gfx2Part *part)
{
    uint32_t decoded = part->once + part->bands * part->body + 2u;
    uint32_t cost = FRAME_FIXED + part->cost + part->bands * part->band_cost;

    CONS32_GFX2_LIST[part->word] = GFX2_JUMP(GFX2_LIST_END);
    for (uint32_t i = 0; i < VRAM_SURFACES; i++) {
        uint32_t slot = GFX2_SCENE_TILE_STORE + i;
        if ((part->surfaces & (1u << (slot - GFX2_SLOT_SCENE_SURFACES))) == 0) {
            withdraw(slot);
        }
    }
    return !part->full && decoded <= GFX2_PART_COMMANDS && cost <= GFX2_PART_COST;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
