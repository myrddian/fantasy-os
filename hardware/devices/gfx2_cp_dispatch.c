/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

#include "gfx2_pp.h"

#include <stddef.h>

/* The dispatch group, opcodes 2x (command-list ISA v1, §Dispatch). BANDS and ENDB open and close
 * a band (gfx2_band.c). DRAW and DRAWD clip and charge in both walks (gfx2_draw.c), and run the
 * pixel processor over the clipped rectangle only while memory is attached (gfx2_pp_run.c). */

#define DRAWD_IMM_RESERVED UINT32_C(0xff00)

/* DRAW has no IMM operand. */
static uint32_t dispatch_draw(Gfx2Cp *cp, uint32_t header, const uint32_t *args)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    Gfx2Rect rect;
    uint32_t code = gfx2_draw_rect(cp, args, &rect);
    if (code != GFX2_VALID) {
        return code;
    }
    gfx2_cp_charge(cp, gfx2_draw_cost(cp, &rect), 0);
    if (cp->memory != NULL) {
        gfx2_pp_draw(cp, &rect);
    }
    return GFX2_VALID;
}

/* IMM holds the sprite slot in 7:0. An enabled sprite loads its uniforms after the charge, in
 * both walks, since they are CP state the next commands see (ruling D7). Its pixels run after
 * the load, so they see the sprite's uniforms, under any row-table override (ruling D11). */
static uint32_t dispatch_drawd(Gfx2Cp *cp, uint32_t header)
{
    uint32_t imm = GFX2_IMM(header);
    if (imm & DRAWD_IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    Gfx2Rect rect;
    bool enabled;
    uint32_t code = gfx2_draw_sprite(cp, imm, &rect, &enabled);
    if (code != GFX2_VALID) {
        return code;
    }
    gfx2_cp_charge(cp, gfx2_draw_cost(cp, &rect), 0);
    if (enabled) {
        gfx2_draw_sprite_load(cp, imm);
    }
    if (enabled && cp->memory != NULL) {
        gfx2_pp_draw(cp, &rect);
    }
    return GFX2_VALID;
}

/* ENDB has no operand. */
static uint32_t dispatch_endb(Gfx2Cp *cp, uint32_t header)
{
    if (GFX2_IMM(header) != 0) {
        return GFX2_ENCODING;
    }
    return gfx2_band_close(cp);
}

/* The table routes only the dispatch opcodes here. */
uint32_t gfx2_cp_dispatch(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args)
{
    switch (GFX2_OPCODE(header)) {
    case GFX2_OP_DRAW:
        return dispatch_draw(cp, header, args);
    case GFX2_OP_DRAWD:
        return dispatch_drawd(cp, header);
    case GFX2_OP_BANDS:
        return gfx2_band_open(cp, state, header, args[0]);
    case GFX2_OP_ENDB:
        return dispatch_endb(cp, header);
    default:
        return GFX2_ENCODING;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
