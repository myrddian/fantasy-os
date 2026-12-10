/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

/* The dispatch group, opcodes 2x (command-list ISA v1, §Dispatch). BANDS and ENDB open and close
 * a band (gfx2_band.c). DRAW and DRAWD have no table row yet, so the walker refuses them before
 * this group is reached. */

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
