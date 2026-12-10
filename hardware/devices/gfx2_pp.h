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
 * rectangle while memory is attached (Task 5). */
typedef struct {
    int32_t x0, y0, x1, y1;
} Gfx2Rect;

uint32_t gfx2_draw_rect(Gfx2Cp *cp, const uint32_t *args, Gfx2Rect *rect);
uint32_t gfx2_draw_sprite(Gfx2Cp *cp, uint32_t slot, Gfx2Rect *rect, bool *enabled);
void gfx2_draw_sprite_load(Gfx2Cp *cp, uint32_t slot);
uint32_t gfx2_draw_cost(const Gfx2Cp *cp, const Gfx2Rect *rect);
void gfx2_pp_draw(const Gfx2Cp *cp, const Gfx2Rect *rect);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
