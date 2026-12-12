/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_PP_H
#define CONS32_GFX2_PP_H

#include "gfx2_cp.h"

/* The pixel processor of pixel-processor ISA v1: program words and their slot encodings. */

#define GFX2_PROGRAM_WORDS_MAX 16
#define GFX2_PROGRAM_WORDS_PER_SLOT 8

/* One program word: the FETCH slot, then the ALU slot. */
typedef struct {
    uint32_t fetch, alu;
} Gfx2PpWord;

/* FETCH slot: FOP 31:28, rd 27:25, CM 24:23, s 22:20, m 19:17, ru 16:14, rv 13:11, 10:0 zero. */
#define GFX2_FETCH(fop, rd, cm, s, m, ru, rv)                                                      \
    ((uint32_t)(fop) << 28 | (uint32_t)(rd) << 25 | (uint32_t)(cm) << 23 | (uint32_t)(s) << 20 |   \
     (uint32_t)(m) << 17 | (uint32_t)(ru) << 14 | (uint32_t)(rv) << 11)
#define GFX2_FETCH_FOP(word) ((word) >> 28)
#define GFX2_FETCH_RD(word) (((word) >> 25) & 7u)
#define GFX2_FETCH_CM(word) (((word) >> 23) & 3u)
#define GFX2_FETCH_S(word) (((word) >> 20) & 7u)
#define GFX2_FETCH_M(word) (((word) >> 17) & 7u)
#define GFX2_FETCH_RU(word) (((word) >> 14) & 7u)
#define GFX2_FETCH_RV(word) (((word) >> 11) & 7u)

/* ALU slot: AOP 31:26, rd 25:23, ra 22:20, I 19, then rb in 18:16 or the immediate in 15:0. */
#define GFX2_ALU(aop, rd, ra, rb)                                                                  \
    ((uint32_t)(aop) << 26 | (uint32_t)(rd) << 23 | (uint32_t)(ra) << 20 | (uint32_t)(rb) << 16)
#define GFX2_ALUI(aop, rd, ra, imm)                                                                \
    ((uint32_t)(aop) << 26 | (uint32_t)(rd) << 23 | (uint32_t)(ra) << 20 | UINT32_C(1) << 19 |     \
     ((uint32_t)(imm) & 0xffffu))
#define GFX2_ALU_AOP(word) ((word) >> 26)
#define GFX2_ALU_RD(word) (((word) >> 23) & 7u)
#define GFX2_ALU_RA(word) (((word) >> 20) & 7u)
#define GFX2_ALU_I(word) (((word) >> 19) & 1u)
#define GFX2_ALU_RB(word) (((word) >> 16) & 7u)
#define GFX2_ALU_IMM(word) ((word) & 0xffffu)

enum gfx2_fop { GFX2_FOP_NOP, GFX2_FOP_TEX, GFX2_FOP_TILE, GFX2_FOP_SPR, GFX2_FOP_DST };

enum gfx2_cm { GFX2_CM_LIN, GFX2_CM_AFF, GFX2_CM_REG };

enum gfx2_aop {
    GFX2_AOP_NOP,
    GFX2_AOP_ADD,
    GFX2_AOP_SUB,
    GFX2_AOP_AND,
    GFX2_AOP_OR,
    GFX2_AOP_XOR,
    GFX2_AOP_SHL,
    GFX2_AOP_SHR,
    GFX2_AOP_SAR,
    GFX2_AOP_MUL16,
    GFX2_AOP_MIN,
    GFX2_AOP_MAX,
    GFX2_AOP_SEL,
    GFX2_AOP_CMPEQ,
    GFX2_AOP_CMPLT,
    GFX2_AOP_CMPGE,
    GFX2_AOP_KEY,
    GFX2_AOP_BANK,
    GFX2_AOP_REMAP,
    GFX2_AOP_LDI,
    GFX2_AOP_LDU,
    GFX2_AOP_LDX,
    GFX2_AOP_LDY,
    GFX2_AOP_OUT,
    GFX2_AOP_COUNT /* 18-3F are invalid. */
};

/* Programs (gfx2_program.c). gfx2_program_word reads word j of the program whose first slot is
 * first: slot first + j / 8, slot words 2 x (j mod 8) and the next. gfx2_program_check returns 0,
 * or DESCRIPTOR when the program leaves slots 32-255 or a word is invalid (§Validation, ruling
 * D4); count is 1 to 16. gfx2_program_charge is r, the largest fetch charge, of a checked
 * program. gfx2_program_bound is the check a draw makes: STATE without a program or with a
 * reference that is not bound as its fetch needs, else 0. */
Gfx2PpWord gfx2_program_word(const uint8_t *set, uint32_t first, uint32_t j);
uint32_t gfx2_program_check(const uint8_t *set, uint32_t first, uint32_t count);
uint32_t gfx2_program_charge(const uint8_t *set, uint32_t first, uint32_t count);
uint32_t gfx2_program_bound(const Gfx2Cp *cp);

/* Draws (gfx2_draw.c). A rectangle is in target pixels, [x0, x1) x [y0, y1), clipped to the band
 * target and the current band; an empty one is all zero. gfx2_draw_rect decodes DRAW's two
 * arguments and gfx2_draw_sprite DRAWD's sprite slot. Each makes its command's checks after the
 * header's own: ENCODING for a width or height outside 1-4,096, DESCRIPTOR for a slot below 32,
 * then STATE outside a band or without a bound program. *enabled is the sprite's enable bit; a
 * disabled sprite covers nothing (ruling D7). gfx2_draw_sprite_load loads an enabled sprite's
 * uniforms. gfx2_draw_cost is the draw's c. gfx2_pp_draw runs the program over a nonempty
 * rectangle while memory is attached, and writes the band's buffer (gfx2_pp_run.c). */
typedef struct {
    int32_t x0, y0, x1, y1;
} Gfx2Rect;

uint32_t gfx2_draw_rect(Gfx2Cp *cp, const uint32_t *args, Gfx2Rect *rect);
uint32_t gfx2_draw_sprite(Gfx2Cp *cp, uint32_t slot, Gfx2Rect *rect, bool *enabled);
void gfx2_draw_sprite_load(Gfx2Cp *cp, uint32_t slot);
uint32_t gfx2_draw_cost(const Gfx2Cp *cp, const Gfx2Rect *rect);
void gfx2_pp_draw(const Gfx2Cp *cp, const Gfx2Rect *rect);

/* One lane's state during a run of the program (§Lane state). A run starts with R0-R7 zero and P
 * set. OUTs are gathered in out and written after the last word, so DST sees before, the output
 * byte as it was before the run (ruling D8). */
typedef struct {
    uint32_t r[8];
    bool p;
    int32_t x, y;    /* The pixel, in target coordinates. */
    uint32_t before; /* The output byte before this run. */
    uint32_t out;    /* The last OUT that wrote. */
    bool wrote;
} Gfx2Lane;

/* What a row's pixels share: the CP, and its uniforms with the row table's override applied. */
typedef struct {
    const Gfx2Cp *cp;
    uint32_t uniform[GFX2_UNIFORMS];
} Gfx2PpRow;

/* The pixel processor. gfx2_pp_row_uniforms fills the row for target row y: the CP's uniforms,
 * with the row table's words in place of U f to U f + k - 1 while the table is enabled, memory
 * is attached and y is below the table surface's height (ruling D11); the CP's own uniforms
 * never change (gfx2_pp_run.c). gfx2_pp_fetch is the value a word's FETCH slot gives the lane
 * (gfx2_pp_fetch.c), which the caller stores in rd unless the fetch is NOP; a fetch never
 * changes P. gfx2_pp_alu applies an ALU slot to the lane (gfx2_pp_alu.c). */
void gfx2_pp_row_uniforms(const Gfx2Cp *cp, uint32_t y, Gfx2PpRow *row);
uint32_t gfx2_pp_fetch(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane);
void gfx2_pp_alu(const Gfx2PpRow *row, uint32_t alu, Gfx2Lane *lane);

/* Source coordinates (gfx2_pp_affine.c). gfx2_pp_numerators gives AX and AY, the exact
 * numerators of §Affine accumulators for the pixel (x, y), from the uniforms: the background
 * form, or with sprite set the sprite form. Contract: (x, y) is a target pixel, so |x| and |y|
 * are at most 4,096. Each numerator is then below 2^50 in magnitude and is formed without
 * wrapping (ruling D9); the routine does not promise that for other coordinates.
 * gfx2_pp_source is the source point a fetch samples for the lane, by its coordinate mode: LIN,
 * AFF (floor_div of the numerators by 2^17, in the sprite form for SPR) or REG (the registers,
 * signed). */
void gfx2_pp_numerators(const uint32_t *uniform, bool sprite, int32_t x, int32_t y, int64_t *ax,
                        int64_t *ay);
void gfx2_pp_source(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane, int64_t *sx,
                    int64_t *sy);

/* Samples (gfx2_pp_fetch.c). Each reads its surfaces through raw V2 pointers and gives 0, a
 * transparent sample, where a rule or a guard fails; no read leaves a surface's extent or its
 * TRAM space. gfx2_resident is the residency test (ruling P2): bytes bytes, at least one, from
 * address first of the surface's space lie inside its extent,
 * [BASE, BASE + (height - 1) x STRIDE + row bytes).
 *
 * gfx2_sample_tex is the TEX sample of an input-TRAM surface at the source point: the byte at
 * 8 bpp, or the nibble at 4 bpp. With the surface's wrap bit the point is reduced modulo the
 * width and height; without it a point outside the surface is transparent.
 *
 * gfx2_sample_tile is the TILE sample, V1's background sample: a map-RAM surface and a 4 bpp
 * tile set in input TRAM, with LAYER from the row's U17. A text layer (affine clear) always
 * wraps; an affine one wraps with LAYER bit 13 and is transparent outside the map without it.
 * A map entry is two bytes and a texel one, each resident or the sample is transparent. A
 * LAYER size code of 3 is transparent everywhere (ruling D10).
 *
 * gfx2_sample_spr is the SPR sample, V1's sprite sample, of a 4 bpp tile set in input TRAM,
 * with the sprite's size and tile base from the row's U26 and its flips and bank from U27. A
 * point outside the sprite's pixels, or a tile outside the set, is transparent. */
bool gfx2_resident(const Gfx2Surface *surface, uint64_t first, uint32_t bytes);
uint32_t gfx2_sample_tex(const Gfx2PpRow *row, const Gfx2Surface *surface, int64_t sx, int64_t sy);
uint32_t gfx2_sample_tile(const Gfx2PpRow *row, const Gfx2Surface *map, const Gfx2Surface *tiles,
                          bool affine, int64_t sx, int64_t sy);
uint32_t gfx2_sample_spr(const Gfx2PpRow *row, const Gfx2Surface *tiles, int64_t sx, int64_t sy);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
