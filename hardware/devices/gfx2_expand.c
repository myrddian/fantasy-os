/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer.h"

/* The geometry of EXPAND (command-list ISA v1, §Transfers). Its source is read as bits: SRC_XY
 * and the clip width count pixels of a format-0 surface (ruling T4), and a retained row starts at
 * the byte holding its first bit, the bits before it being the shift, as V1's expand does
 * (peripherals v11). The destination is a byte rectangle like any other. Every check reads the
 * descriptor words and the surfaces only (ruling T13). */

#define FORMAT_1BPP 0
#define BACKGROUND_SHIFT 8
#define TRANSPARENT_BIT 16

/* The source's pixel rectangle in the transfer rectangle's coordinates: [-X, width - X) x
 * [-Y, height - Y). A format-0 row of width pixels lies inside its row bytes. */
static Video_Box pixel_box(const Gfx2Surface *surface, uint32_t xy)
{
    int32_t x = video_signed_halfword(xy);
    int32_t y = video_signed_halfword(xy >> 16);
    return (Video_Box){-x, -y, (int32_t)surface->width - x, (int32_t)surface->height - y};
}

/* The retained source: bit = SRC_X + left, the shift bit & 7, and the first byte BASE +
 * (SRC_Y + top) x STRIDE + (bit >> 3). The box lies inside the pixel rectangle, so bit + W is at
 * most the width and the ceil((shift + W) / 8) bytes of each row end inside its row bytes. */
static void source_resolve(const Gfx2Surface *surface, uint32_t xy, Video_Box box, VideoBlit *blit)
{
    uint32_t bit = (uint32_t)(video_signed_halfword(xy) + box.left);
    uint32_t row = (uint32_t)(video_signed_halfword(xy >> 16) + box.top);
    blit->source_shift = (uint8_t)(bit & 7u);
    blit->source = gfx2_transfer_operand_at(surface, (uint64_t)row * surface->stride + (bit >> 3));
}

uint32_t gfx2_expand_resolve(const Gfx2Cp *cp, const uint32_t *words, Gfx2Transfer *transfer)
{
    (void)cp;
    if (transfer->source.format != FORMAT_1BPP) {
        return GFX2_TRANSFER;
    }
    VideoBlit *blit = &transfer->blit;
    uint32_t mode = words[GFX2_TRANSFER_MODE];
    blit->background = (uint8_t)(mode >> BACKGROUND_SHIFT);
    blit->transparent = ((mode >> TRANSPARENT_BIT) & 1u) != 0;

    uint32_t size = words[GFX2_TRANSFER_SIZE];
    uint32_t src_xy = words[GFX2_TRANSFER_SRC_XY];
    uint32_t dst_xy = words[GFX2_TRANSFER_DST_XY];
    Video_Box box = {0, 0, (int32_t)(size & 0xffffu), (int32_t)(size >> 16)};
    box = video_intersect(box, pixel_box(&transfer->source, src_xy));
    box = video_intersect(box, gfx2_transfer_box(&transfer->destination, dst_xy));
    if (box.left >= box.right || box.top >= box.bottom) {
        return GFX2_VALID;
    }
    blit->width = (uint32_t)(box.right - box.left);
    blit->height = (uint32_t)(box.bottom - box.top);
    source_resolve(&transfer->source, src_xy, box, blit);
    blit->destination = gfx2_transfer_operand(&transfer->destination, dst_xy, box);

    /* V1 refuses an expand whose intervals intersect at any stride (ruling T5). */
    return video_blit_overlap_refused(blit) ? GFX2_TRANSFER : GFX2_VALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
