/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

/* What a transfer costs the frame (spec/graphics/command-list-v1.md#transfers): its command,
 * 1 + BLIT_EDGES, and its bytes in the frame's memory term. The batch counts both against half
 * of FRAME_COST_MAX, so the figures are upper bounds that need no operand address. */

int32_t gfx2_signed_half(uint32_t value)
{
    return (int32_t)((value & 0xffffu) ^ 0x8000u) - 0x8000;
}

/* The steps of a line: the longer side of its box, both ends included. */
static uint32_t line_steps(const Gfx2Transfer *t)
{
    int32_t dx = gfx2_signed_half(t->end_xy) - gfx2_signed_half(t->dst_xy);
    int32_t dy = gfx2_signed_half(t->end_xy >> 16) - gfx2_signed_half(t->dst_xy >> 16);
    uint32_t across = (uint32_t)(dx < 0 ? -dx : dx);
    uint32_t down = (uint32_t)(dy < 0 ? -dy : dy);

    return (across > down ? across : down) + 1u;
}

/* The bytes a row of the source holds: the rectangle's, or an EXPAND's bits from any bit offset. */
static uint32_t source_bytes(const Gfx2Transfer *t)
{
    uint32_t width = t->size & 0xffffu;

    if (t->op == GFX2_OP_FILL || t->op == GFX2_OP_LINE) {
        return 0;
    }
    return t->op == GFX2_OP_EXPAND ? (width + 7u) / 8u + 1u : width;
}

/* 1 + BLIT_EDGES with T taken at its largest: a row of W bytes is ceil((1 + W) / 2) transfers at
 * any byte offset, and a logic mode reads each destination transfer before it writes it. */
uint32_t gfx2_cost(const Gfx2Transfer *t)
{
    uint32_t width = t->size & 0xffffu;
    uint32_t height = t->size >> 16;
    uint32_t passes = (t->mode & 3u) != 0 ? 2u : 1u;

    if (t->op == GFX2_OP_LINE) {
        uint32_t steps = line_steps(t);
        return 1u + 32u + steps + 2u * passes * steps;
    }
    if (width == 0 || height == 0) {
        return 0;
    }
    uint32_t transfers = passes * gfx_row_transfers(width);
    if (source_bytes(t) != 0) {
        transfers += gfx_row_transfers(source_bytes(t));
    }
    return 1u + 32u + 8u * height + 2u * height * transfers;
}

/* What a transfer adds to the frame's cost: its command, and its bytes in the memory term. */
uint32_t gfx2_charge(const Gfx2Transfer *t)
{
    uint32_t passes = (t->mode & 3u) != 0 ? 2u : 1u;
    uint32_t bytes;

    if (t->op == GFX2_OP_LINE) {
        bytes = passes * line_steps(t);
    } else {
        bytes = (t->size >> 16) * (passes * (t->size & 0xffffu) + source_bytes(t));
    }
    return gfx2_cost(t) + (bytes + 7u) / 8u;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
