/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TRANSFER_H
#define CONS32_GFX2_TRANSFER_H

#include "gfx2_cp.h"
#include "video_blit.h"
#include "video_internal.h"

/* A transfer command resolved into the V1 Blitter's record, so the V1 cost, overlap, logic,
 * expand and line routines stay the single definition of the arithmetic. Each operand's surface
 * holds its space key, and its offset the byte in that space or display page. The key is not a
 * V1 surface: only V1 routines that compare operands or take raw pointers may see the record,
 * never one that resolves a surface to memory. */
typedef struct {
    VideoBlit blit;
    Gfx2Surface source, destination;
} Gfx2Transfer;

/* The word positions of a transfer descriptor, those of the v11 queue descriptor. */
enum gfx2_transfer_word {
    GFX2_TRANSFER_SOURCE,
    GFX2_TRANSFER_DESTINATION,
    GFX2_TRANSFER_SRC_XY,
    GFX2_TRANSFER_DST_XY,
    GFX2_TRANSFER_SIZE = 6,
    GFX2_TRANSFER_COLOR,
    GFX2_TRANSFER_MODE,
    GFX2_TRANSFER_END_XY,
};

/* Resolves the transfer descriptor in the slot for the opcode: the checks of §Transfers in
 * order, then the joint clip. It reads set data only and returns a validation code. A rectangle
 * clipped to nothing is valid and leaves the width and height 0. */
uint32_t gfx2_transfer_resolve(const Gfx2Cp *cp, uint32_t opcode, uint32_t slot,
                               Gfx2Transfer *transfer);

/* The geometry of EXPAND (gfx2_expand.c) and LINE (gfx2_line.c), once gfx2_transfer_resolve has
 * read the descriptor's words, checked its fields and spaces, and filled the operation, colour,
 * logic mode and operand surfaces. Each reads the words and the surfaces only and returns a
 * validation code. */
uint32_t gfx2_expand_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer);
uint32_t gfx2_line_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer);

/* Shared by the resolvers. gfx2_transfer_box is a surface's byte rectangle, row bytes x height
 * (ruling T4), in the coordinates of a transfer rectangle placed at xy. gfx2_transfer_operand is
 * the operand whose first retained byte is BASE + (Y + top) x STRIDE + X + left. */
Video_Box gfx2_transfer_box(const Gfx2Surface *surface, uint32_t xy);
VideoBlitOperand gfx2_transfer_operand(const Gfx2Surface *surface, uint32_t xy, Video_Box box);
VideoBlitOperand gfx2_transfer_operand_at(const Gfx2Surface *surface, uint64_t offset);

/* Performs a resolved transfer on the device array attached to cp, in V1's row and byte order,
 * or V1's step order for a line (gfx2_transfer_run.c). It does nothing for an empty rectangle.
 * The caller has charged it, and cp->memory is not NULL. */
void gfx2_transfer_run(const Gfx2Cp *cp, const Gfx2Transfer *transfer);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
