/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

/* ROWTAB and RTAB (§Commands, State; rulings D5 and D6). Both only latch bindings in the CP
 * state. Every check reads the list and descriptor words and the CP state, never device memory
 * (ruling T13), so the pre-pass and the frame agree. */

#define ROWTAB_IMM_RESERVED UINT32_C(0xfef8)
#define ROWTAB_ENABLE UINT32_C(0x100)
#define ROWTAB_ARG_RESERVED UINT32_C(0xfffff8e0)
#define ROWTAB_WORD_BYTES 4
#define RTAB_IMM_RESERVED UINT32_C(0xfc00)
#define RTAB_SLOT_LAST UINT32_C(255)
#define RTAB_SLOTS 4
#define COST_TABLE 2
#define UNIFORM_SETTABLE 28 /* U0-U27 are writable. */

/* With the table enabled, the binding must hold an input-TRAM surface whose rows hold the k
 * words. The slot is latched, so a later SURF of the binding does not move the table. */
static uint32_t rowtab_resolve(const Gfx2Cp *cp, uint32_t binding, uint32_t count, uint32_t *slot)
{
    Gfx2Surface surface;
    *slot = cp->surface[binding];
    if (!gfx2_surface_read(cp->set, *slot, &surface) || surface.space != GFX2_SPACE_INPUT ||
        surface.row_bytes < ROWTAB_WORD_BYTES * count) {
        return GFX2_STATE;
    }
    return GFX2_VALID;
}

/* IMM holds the binding in 2:0 and the enable in 8. The argument holds the first uniform in 4:0
 * and the words per row - 1 in 10:8, which must stay within U0-U27. */
uint32_t gfx2_cp_rowtab(Gfx2Cp *cp, uint32_t header, uint32_t argument)
{
    uint32_t imm = GFX2_IMM(header);
    uint32_t first = argument & 0x1fu;
    uint32_t count = ((argument >> 8) & 7u) + 1;
    if ((imm & ROWTAB_IMM_RESERVED) || (argument & ROWTAB_ARG_RESERVED) ||
        first + count > UNIFORM_SETTABLE) {
        return GFX2_ENCODING;
    }
    Gfx2RowTable table = {0, 0, 0, false};
    if (imm & ROWTAB_ENABLE) {
        uint32_t code = rowtab_resolve(cp, imm & 7u, count, &table.slot);
        if (code != GFX2_VALID) {
            return code;
        }
        table.first = first;
        table.count = count;
        table.enabled = true;
    }
    gfx2_cp_charge(cp, COST_TABLE, 0);
    cp->rowtab = table;
    return GFX2_VALID;
}

/* IMM holds the first slot in 7:0 and the table in 9:8. The four slots must lie in 32-255. */
uint32_t gfx2_cp_rtab(Gfx2Cp *cp, uint32_t header)
{
    uint32_t imm = GFX2_IMM(header);
    if (imm & RTAB_IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    uint32_t first = imm & 0xffu;
    if (first < GFX2_FREE_SLOT || first + RTAB_SLOTS - 1 > RTAB_SLOT_LAST) {
        return GFX2_DESCRIPTOR;
    }
    gfx2_cp_charge(cp, COST_TABLE, 0);
    cp->remap[(imm >> 8) & 3u] = first;
    return GFX2_VALID;
}
