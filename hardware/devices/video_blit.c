/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"

#include "video_internal.h"
#include "video_list_queue.h"

#include <string.h>

static uint32_t operand_transfers(VideoBlitOperand operand, uint32_t width, uint32_t height)
{
    uint32_t transfers = height * ((width + 1) / 2);
    if ((width & 1) == 0) {
        /* Only even widths incur an extra transfer for an odd row start. */
        uint32_t first_odd = operand.offset & 1;
        uint32_t odd_rows = (operand.stride & 1) ? (height + first_odd) / 2 : height * first_odd;
        transfers += odd_rows;
    }
    return transfers;
}

/* A line has no rows: one edge per undrawn step and one destination transfer per drawn pixel. A line
 * whose bounding box misses the extent takes no steps at all (ruling B-R8). */
static uint32_t line_cost(const VideoBlit *blit)
{
    VideoLineCount count = video_blit_line_walk(blit, NULL);
    if (count.drawn == 0 && count.undrawn == 0) {
        return 0;
    }
    uint32_t transfers = count.drawn;
    if (blit->mode != VIDEO_BLIT_LOGIC_REPLACE) {
        transfers *= 2;
    }
    return 32 + count.undrawn + 2 * transfers;
}

uint32_t video_blit_cost(const VideoBlit *blit)
{
    if (blit->operation == VIDEO_BLIT_LINE) {
        return line_cost(blit);
    }
    if (blit->width == 0 || blit->height == 0) {
        return 0;
    }

    /* A logic mode reads each destination transfer before it writes it. */
    uint32_t transfers = operand_transfers(blit->destination, blit->width, blit->height);
    if (blit->mode != VIDEO_BLIT_LOGIC_REPLACE) {
        transfers *= 2;
    }
    if (blit->operation != VIDEO_BLIT_FILL) {
        transfers += operand_transfers(blit->source, video_blit_source_width(blit), blit->height);
    }
    return 32 + 8 * blit->height + 2 * transfers;
}

static void copy_keyed_row(const uint8_t *source, uint8_t *destination, uint32_t width, uint8_t key,
                           bool reverse)
{
    for (uint32_t column = 0; column < width; column++) {
        uint32_t index = reverse ? width - 1 - column : column;
        uint8_t pixel = source[index];
        if (pixel != key) {
            destination[index] = pixel;
        }
    }
}

static void replace_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source,
                        bool reverse)
{
    switch (blit->operation) {
    case VIDEO_BLIT_COPY:
        memmove(destination, source, blit->width);
        break;
    case VIDEO_BLIT_FILL:
        memset(destination, blit->color, blit->width);
        break;
    case VIDEO_BLIT_COLOR_KEY:
        copy_keyed_row(source, destination, blit->width, blit->color, reverse);
        break;
    default:
        break;
    }
}

void video_blit_rows(const VideoBlit *blit, uint8_t *destination, const uint8_t *source)
{
    bool reverse = video_blit_overlap(blit) && blit->destination.offset > blit->source.offset;

    for (uint32_t row = 0; row < blit->height; row++) {
        uint32_t index = reverse ? blit->height - 1 - row : row;
        const uint8_t *source_row = source + index * blit->source.stride;
        uint8_t *destination_row = destination + index * blit->destination.stride;
        if (blit->operation == VIDEO_BLIT_EXPAND) {
            video_blit_expand_row(blit, destination_row, source_row);
        } else if (blit->mode != VIDEO_BLIT_LOGIC_REPLACE) {
            video_blit_logic_row(blit, destination_row, source_row, reverse);
        } else {
            replace_row(blit, destination_row, source_row, reverse);
        }
    }
}

static void transfer(uint8_t *state, const VideoBlit *blit)
{
    const uint8_t *source =
        state + video_surface_region(blit->source.surface).offset + blit->source.offset;
    uint8_t *destination =
        state + video_surface_region(blit->destination.surface).offset + blit->destination.offset;
    video_blit_rows(blit, destination, source);
}

/* A queue entry's BLIT_EDGES includes its descriptor fetch, which has already run, so only the
 * operation remains (peripherals v11). */
static void admit(uint8_t *state, const VideoBlit *blit, uint32_t fetch_edges)
{
    uint32_t edges = video_blit_cost(blit);
    video_extension_write(state, VIDEO_BLIT_EDGES, edges + fetch_edges);
    video_extension_write(state, VIDEO_BLIT_REMAINING, edges);
    if (edges + fetch_edges == 0) {
        /* An empty operation retires on its START edge. Nothing reads PENDING between this bus
         * transaction and the edge's video tick, so raising it here is the same as in the tick. */
        irq_raise(state, IRQ_BLIT);
        return;
    }
    if (edges == 0) {
        /* An empty queue entry retires on its admission edge and holds no locks. */
        return;
    }

    /* A line has no source, so its source offset and stride words keep its end points. */
    bool line = blit->operation == VIDEO_BLIT_LINE;
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC, blit->source.surface);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, blit->destination.surface);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_OFFSET,
                          line ? blit->line_start : blit->source.offset);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_OFFSET, blit->destination.offset);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC_STRIDE,
                          line ? blit->line_end : blit->source.stride);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST_STRIDE, blit->destination.stride);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SIZE, (blit->height << 16) | blit->width);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_COMMAND,
                          ((uint32_t)blit->source_shift << 16) | ((uint32_t)blit->color << 8) |
                              ((uint32_t)blit->mode << 4) | (uint32_t)blit->operation);

    /* Operand locks and page selection hide the full reference-model result until retirement. */
    if (line) {
        uint8_t *extent = state + video_surface_region(blit->destination.surface).offset +
                          blit->destination.offset;
        video_blit_line_walk(blit, extent);
    } else {
        transfer(state, blit);
    }
}

enum video_blit_result video_blit_issue(uint8_t *state, uint32_t operation, uint32_t fetch_edges,
                                      bool guarded, uint32_t draw_pins)
{
    uint32_t mode = video_read(state, VIDEO_BLIT_MODE);
    VideoBlit blit = {
        .operation = (enum video_blit_operation)operation,
        .color = (uint8_t)video_extension_read(state, VIDEO_BLIT_COLOR),
        .mode = (uint8_t)(mode & 3),
        .background = (uint8_t)(mode >> 8),
        .transparent = (mode >> 16 & 1) != 0,
    };
    enum video_blit_result result;
    if (video_list_blit_pinned(state, operation, draw_pins)) {
        result = VIDEO_BLIT_ENGINE_BUSY;
    } else if (video_read(state, VIDEO_STATE) == VIDEO_BUSY) {
        result = VIDEO_BLIT_RENDER_BUSY;
    } else {
        result = video_blit_resolve(state, &blit);
    }
    if (guarded && result == VIDEO_BLIT_ACCEPTED) {
        if (!video_list_queue_operands(state, &blit)) {
            return VIDEO_BLIT_QUEUE_INVALID;
        }
        uint32_t admitted = video_list_read(state, VIDEO_LIST_QUEUE_ADMITTED);
        video_list_write(state, VIDEO_LIST_QUEUE_ADMITTED, admitted + 1);
    }
    video_extension_write(state, VIDEO_BLIT_RESULT, result);
    if (result == VIDEO_BLIT_ACCEPTED) {
        admit(state, &blit, fetch_edges);
    }
    return result;
}

uint64_t video_blit_start(uint8_t *state, uint32_t value)
{
    if (value < VIDEO_BLIT_COPY || value > VIDEO_BLIT_LINE) {
        return BUS_REFUSAL(VALUE);
    }
    if (video_blit_status_busy(state)) {
        video_extension_write(state, VIDEO_BLIT_RESULT, VIDEO_BLIT_ENGINE_BUSY);
    } else {
        video_blit_issue(state, value, 0, false, 0);
    }
    return CONS32_BUS_READY;
}

/* A descriptor fetch edge of a queue does no other Blitter work. */
void video_blit_tick(uint8_t *state, bool list_enabled, uint32_t draw_pins)
{
    if (video_blit_queue_step(state, list_enabled, draw_pins)) {
        return;
    }
    uint32_t remaining = video_extension_read(state, VIDEO_BLIT_REMAINING);
    if (remaining == 0) {
        return;
    }
    video_extension_write(state, VIDEO_BLIT_REMAINING, remaining - 1);
    if (remaining == 1) {
        for (uint32_t word = VIDEO_BLIT_ACTIVE_SRC; word <= VIDEO_BLIT_ACTIVE_COMMAND; word++) {
            video_extension_write(state, (enum video_extension_word)word, 0);
        }
        /* Inside a queue, source 7 rises once, when the queue ends (ruling B-R3). */
        if (!video_blit_queue_retire(state)) {
            irq_raise(state, IRQ_BLIT);
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
