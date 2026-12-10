/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TRANSFER_H
#define CONS32_GFX2_TRANSFER_H

#include "gfx2_cp.h"
#include "video_blit.h"

/* A transfer command resolved into the V1 Blitter's record, so the V1 cost, overlap, logic,
 * expand and line routines stay the single definition of the arithmetic. Each operand's surface
 * holds its space key, and its offset the byte in that space or display page. */
typedef struct {
    VideoBlit blit;
    Gfx2Surface source, destination;
} Gfx2Transfer;

/* Resolves the transfer descriptor in the slot for the opcode: the checks of §Transfers in
 * order, then the joint clip. It reads set data only and returns a validation code. A rectangle
 * clipped to nothing is valid and leaves the width and height 0. */
uint32_t gfx2_transfer_resolve(const Gfx2Cp *cp, uint32_t opcode, uint32_t slot,
                               Gfx2Transfer *transfer);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
