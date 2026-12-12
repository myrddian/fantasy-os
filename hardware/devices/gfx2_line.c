/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer.h"

/* The geometry of LINE (command-list ISA v1, §Transfers). The extent is the destination's byte
 * rectangle, row bytes x height at BASE with its STRIDE, as a raw V1 destination's is its
 * BLIT_SIZE rectangle (peripherals v11, ruling B-R9). DST_XY is the start point in it and END_XY
 * the end point; V1's stepper draws only the pixels inside the extent. A line has no source and
 * overlaps nothing. */

uint32_t gfx2_line_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer)
{
    (void)cp;
    const Gfx2Surface *destination = &transfer->destination;
    VideoBlit *blit = &transfer->blit;
    blit->destination = gfx2_transfer_operand_at(destination, 0);
    blit->width = destination->row_bytes;
    blit->height = destination->height;
    blit->line_start = words[GFX2_TRANSFER_DST_XY];
    blit->line_end = words[GFX2_TRANSFER_END_XY];
    return GFX2_VALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
