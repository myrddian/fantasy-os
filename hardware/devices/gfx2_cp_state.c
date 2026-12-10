/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

#include "gfx2_pp.h"

/* The state commands of command-list ISA v1 (§Commands, State): SURF, PROG, UNI and UNIL. They
 * change only the CP state of the running frame, so the pre-pass and the frame run them
 * identically and they never touch device memory. Every check reads the list and descriptor words
 * only. */

#define UNIFORM_SETTABLE 28 /* U0-U27 are writable. U28-U31 belong to the machine. */
#define SURF_IMM_RESERVED UINT32_C(0xe0f8)
#define UNI_IMM_RESERVED UINT32_C(0xffe0)
#define PROG_IMM_RESERVED UINT32_C(0xf000)
#define UNIL_IMM_RESERVED UINT32_C(0xff00)
#define UNIL_ARG_RESERVED UINT32_C(0xfff0f0e0)

#define COST_SURF 4
#define COST_PROG 1
#define COST_UNI 1

/* IMM names the binding in 2:0 and the surface slot in 12:8. A front role is a page that may
 * only be a transfer source, so it cannot be bound (ruling T9). */
static uint32_t state_surf(Gfx2Cp *cp, uint32_t header)
{
    uint32_t imm = GFX2_IMM(header);
    if (imm & SURF_IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    uint32_t slot = (imm >> 8) & 0x1fu;
    Gfx2Surface surface;
    if (!gfx2_surface_read(cp->set, slot, &surface)) {
        return GFX2_DESCRIPTOR;
    }
    if (surface.role == GFX2_ROLE_RASTER_FRONT || surface.role == GFX2_ROLE_SCENE_FRONT) {
        return GFX2_TRANSFER;
    }
    gfx2_cp_charge(cp, COST_SURF, 0);
    cp->surface[imm & 7u] = slot;
    return GFX2_VALID;
}

/* IMM holds the first slot in 7:0 and the word count - 1 in 11:8. The program is checked each
 * time PROG runs (ruling D4); its charge r is fixed here for the draws that follow. */
static uint32_t state_prog(Gfx2Cp *cp, uint32_t header)
{
    uint32_t imm = GFX2_IMM(header);
    if (imm & PROG_IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    uint32_t first = imm & 0xffu;
    uint32_t count = ((imm >> 8) & 0xfu) + 1;
    uint32_t code = gfx2_program_check(cp->set, first, count);
    if (code != GFX2_VALID) {
        return code;
    }
    gfx2_cp_charge(cp, COST_PROG, 0);
    cp->program.first = first;
    cp->program.count = count;
    cp->program.charge = gfx2_program_charge(cp->set, first, count);
    return GFX2_VALID;
}

static uint32_t state_uni(Gfx2Cp *cp, uint32_t header, const uint32_t *args)
{
    uint32_t imm = GFX2_IMM(header);
    if ((imm & UNI_IMM_RESERVED) || (imm & 0x1fu) >= UNIFORM_SETTABLE) {
        return GFX2_ENCODING;
    }
    gfx2_cp_charge(cp, COST_UNI, 0);
    cp->uniform[imm & 0x1fu] = args[0];
    return GFX2_VALID;
}

/* The argument holds the first uniform in 4:0, count - 1 in 11:8 and the first slot word in
 * 19:16. The run must stay within U0-U27 and within one slot. */
static uint32_t state_unil(Gfx2Cp *cp, uint32_t header, const uint32_t *args)
{
    uint32_t imm = GFX2_IMM(header);
    if (imm & UNIL_IMM_RESERVED) {
        return GFX2_ENCODING;
    }
    if (imm < GFX2_FREE_SLOT) {
        return GFX2_DESCRIPTOR;
    }
    uint32_t first = args[0] & 0x1fu;
    uint32_t count = ((args[0] >> 8) & 0xfu) + 1;
    uint32_t word = (args[0] >> 16) & 0xfu;
    if ((args[0] & UNIL_ARG_RESERVED) || first + count > UNIFORM_SETTABLE ||
        word + count > GFX2_SLOT_WORDS) {
        return GFX2_ENCODING;
    }
    gfx2_cp_charge(cp, 1 + count, 0);
    for (uint32_t i = 0; i < count; i++) {
        cp->uniform[first + i] = gfx2_slot_word(cp->set, imm, word + i);
    }
    return GFX2_VALID;
}

/* The table routes only the state opcodes here. */
uint32_t gfx2_cp_state(Gfx2Cp *cp, const uint8_t *state, uint32_t header, const uint32_t *args)
{
    (void)state;
    switch (GFX2_OPCODE(header)) {
    case GFX2_OP_SURF:
        return state_surf(cp, header);
    case GFX2_OP_PROG:
        return state_prog(cp, header);
    case GFX2_OP_UNI:
        return state_uni(cp, header, args);
    case GFX2_OP_UNIL:
        return state_unil(cp, header, args);
    case GFX2_OP_ROWTAB:
        return gfx2_cp_rowtab(cp, header, args[0]);
    case GFX2_OP_RTAB:
        return gfx2_cp_rtab(cp, header);
    default:
        return GFX2_ENCODING;
    }
}
