/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <cons32_gfx2.h>

/* The five pixel programs of a V1 scene (spec/graphics/pixel-processor-v1.md#v1-equivalence,
 * ruling L13), two words each, a FETCH slot and an ALU slot a word: the sample, KEY R0, 0, and
 * OUT R0, so index 0 is transparent. The backdrop reads its colour from U0 with LDU, where a row
 * table can change it. A batch without a scene may use the slots for transfers, and the scene
 * builder writes the programs again when it has. */

#define FOP_TILE 2u
#define FOP_SPR 3u
#define MODE_LIN 0u
#define MODE_AFF 1u
#define FETCH(fop, mode, tiles, map) ((fop) << 28 | (mode) << 23 | (tiles) << 20 | (map) << 17)
#define TILE(mode) FETCH(FOP_TILE, mode, GFX2_BIND_TILES, GFX2_BIND_MAP)
#define SPR(mode) FETCH(FOP_SPR, mode, GFX2_BIND_SPRITE_TILES, 0u)
#define ALU_IMMEDIATE(aop, value) ((aop) << 26 | 1u << 19 | (value))
#define KEY0 ALU_IMMEDIATE(0x10u, 0u)
#define LDU0 ALU_IMMEDIATE(0x14u, 0u)
#define OUT0 (0x17u << 26)

static const uint32_t programs[5][4] = {
    {0, LDU0, 0, OUT0},
    {TILE(MODE_LIN), KEY0, 0, OUT0},
    {TILE(MODE_AFF), KEY0, 0, OUT0},
    {SPR(MODE_LIN), KEY0, 0, OUT0},
    {SPR(MODE_AFF), KEY0, 0, OUT0},
};

void gfx2_programs_write(void)
{
    for (uint32_t i = 0; i < 5u; i++) {
        uint32_t words[CONS32_GFX2_SLOT_WORDS] = {programs[i][0], programs[i][1], programs[i][2],
                                                  programs[i][3]};
        gfx2_slot_write(GFX2_PROGRAM_BACKDROP + i, words);
    }
    gfx2_state.programs_stale = false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
