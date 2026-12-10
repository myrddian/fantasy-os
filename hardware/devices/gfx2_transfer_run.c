/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer.h"

#include <stddef.h>

/* The effect of a transfer in a frame (command-list ISA v1, §Transfers, §Sequential
 * equivalence). The pixel arithmetic is the V1 Blitter's, through video_blit_rows and
 * video_blit_line_walk, which take raw pointers. The memory is Graphics V2's: each operand's
 * space or display page comes from gfx2_surface_memory. The record's surface fields hold V2
 * space keys, so no V1 routine that resolves a surface to memory may be called here. */

/* The first retained byte of an operand. Validation has kept the surface's extent inside its
 * space or page (ruling T1) and the retained rectangle inside the surface, so the offset and the
 * whole rectangle lie inside that memory. */
static uint8_t *operand_memory(const Gfx2Cp *cp, const Gfx2Surface *surface,
                               const VideoBlitOperand *operand)
{
    return gfx2_surface_memory(cp, surface) + operand->offset;
}

void gfx2_transfer_run(const Gfx2Cp *cp, const Gfx2Transfer *transfer)
{
    const VideoBlit *blit = &transfer->blit;
    if (cp->memory == NULL || blit->width == 0 || blit->height == 0) {
        return;
    }
    /* A line writes only the pixels its stepper finds inside the extent, so every write lies
     * inside the destination surface. */
    if (blit->operation == VIDEO_BLIT_LINE) {
        video_blit_line_walk(blit, operand_memory(cp, &transfer->destination, &blit->destination));
        return;
    }
    uint8_t *destination = operand_memory(cp, &transfer->destination, &blit->destination);
    /* A fill has no source surface and never reads one. Its source pointer is the destination,
     * with the zero stride of its empty operand, so no pointer is formed outside the array. */
    const uint8_t *source = destination;
    if (blit->operation != VIDEO_BLIT_FILL) {
        source = operand_memory(cp, &transfer->source, &blit->source);
    }
    video_blit_rows(blit, destination, source);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
