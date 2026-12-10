/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_VIDEO_BLIT_H
#define CONS32_VIDEO_BLIT_H

#include "video_extension_internal.h"

enum video_blit_operation {
    VIDEO_BLIT_COPY = 1,
    VIDEO_BLIT_FILL,
    VIDEO_BLIT_COLOR_KEY,
    VIDEO_BLIT_EXPAND,
    VIDEO_BLIT_LINE,
};

enum video_blit_result {
    VIDEO_BLIT_ACCEPTED,
    VIDEO_BLIT_ENGINE_BUSY,
    VIDEO_BLIT_RENDER_BUSY,
    VIDEO_BLIT_INVALID_SURFACE,
    VIDEO_BLIT_INVALID_GEOMETRY,
    VIDEO_BLIT_INVALID_OVERLAP,
    VIDEO_BLIT_DESTINATION_SEALED,
};

typedef struct {
    enum video_surface surface;
    uint32_t offset;
    uint32_t stride;
} VideoBlitOperand;

typedef struct {
    VideoBlitOperand source;
    VideoBlitOperand destination;
    uint32_t width;
    uint32_t height;
    enum video_blit_operation operation;
    uint8_t color;
    uint8_t mode;
    /* Expand only: the source bit shift of a left-clipped row and BLIT_MODE's background. */
    uint8_t source_shift;
    uint8_t background;
    bool transparent;
    /* Line only: BLIT_DST_XY and BLIT_END_XY as admitted. A line's width and height are its
     * destination extent. */
    uint32_t line_start;
    uint32_t line_end;
} VideoBlit;

/* A one-pixel line in replace mode: 32 + 2 x 1. */
#define VIDEO_BLIT_MIN_EDGES UINT32_C(34)
/* A full 1024 x 768 copy in a logic mode: T = 3 x 393,216 half-word transfers, so
 * 32 + 8 x 768 + 2 x T edges. */
#define VIDEO_BLIT_MAX_EDGES UINT32_C(2365472)
/* BLIT_MODE bits: logic 1:0, expansion background 15:8, background transparent 16. */
#define VIDEO_BLIT_MODE_MASK UINT32_C(0x1ff03)
#define VIDEO_BLIT_LOGIC_REPLACE 0
#define VIDEO_BLIT_LOGIC_XOR 1
#define VIDEO_BLIT_LOGIC_AND 2
#define VIDEO_BLIT_LOGIC_OR 3

/* The width in bytes of the source rectangle: ceil((shift + W) / 8) for expand, W otherwise. */
static inline uint32_t video_blit_source_width(const VideoBlit *blit)
{
    if (blit->operation == VIDEO_BLIT_EXPAND) {
        return (blit->source_shift + blit->width + 7) / 8;
    }
    return blit->width;
}

/* The row width of a framebuffer surface, or 0 for a raw one. */
uint32_t video_blit_raster_width(enum video_surface surface);
bool video_blit_operand_fits(VideoBlitOperand operand, uint32_t width, uint32_t height);
bool video_blit_overlap(const VideoBlit *blit);
/* Intersecting intervals that v5 refuses: unequal strides, or any stride for expand. */
bool video_blit_overlap_refused(const VideoBlit *blit);
enum video_blit_result video_blit_resolve(const uint8_t *state, VideoBlit *blit);
uint32_t video_blit_cost(const VideoBlit *blit);
/* The logic stage: the byte to write, from the byte already there and the incoming one. */
uint8_t video_blit_logic(uint32_t mode, uint8_t old, uint8_t incoming);
/* Writes one row through the logic stage, in the order that keeps an overlapping move exact. */
void video_blit_logic_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source,
                          bool reverse);
/* Expands one row of 1-bit source into destination bytes through the logic stage. */
void video_blit_expand_row(const VideoBlit *blit, uint8_t *destination, const uint8_t *source);
/* Runs a rectangle operation over raw memory: each pointer addresses its operand's first retained
 * byte, and the record gives the strides, the size and the operation. The row and byte order are
 * V1's: descending when the operands' intervals overlap and the destination offset is above the
 * source's. The operands' surfaces and offsets are only compared, never resolved to memory, so
 * the caller may run it on any array. A fill never reads its source. */
void video_blit_rows(const VideoBlit *blit, uint8_t *destination, const uint8_t *source);
/* The steps of a line whose pixel falls inside the extent, and those outside it. */
typedef struct {
    uint32_t drawn;
    uint32_t undrawn;
} VideoLineCount;

/* Steps the line over the extent of width x height at the destination offset and stride. With an
 * extent pointer, it also writes the drawn pixels through the logic stage. */
VideoLineCount video_blit_line_walk(const VideoBlit *blit, uint8_t *extent);
uint64_t video_blit_start(uint8_t *state, uint32_t value);
/* Admits an operation from the argument registers under the START rules, except the busy test.
 * BLIT_EDGES reports fetch_edges plus the operation, and BLIT_REMAINING the operation alone.
 * Records and returns the result. */
enum video_blit_result video_blit_issue(uint8_t *state, uint32_t operation, uint32_t fetch_edges,
                                      bool guarded, uint32_t draw_pins);
void video_blit_tick(uint8_t *state, bool list_enabled, uint32_t draw_pins);

/* The descriptor queue, peripherals v11. A descriptor is 12 words read in 48 edges. */
#define VIDEO_BLIT_DESCRIPTOR_BYTES UINT32_C(48)
#define VIDEO_BLIT_DESCRIPTOR_EDGES UINT32_C(48)
/* The queue result for a descriptor that a register write would refuse. */
#define VIDEO_BLIT_QUEUE_INVALID UINT32_C(7)
/* The engine is in use: a blit counts down or a queue runs. SUBMIT and flips wait for it. */
bool video_blit_busy(const uint8_t *state);
/* BLIT_STATUS BUSY: the engine is in use or a queue waits for the vertical blank. */
bool video_blit_status_busy(const uint8_t *state);
bool video_blit_queue_address_valid(uint32_t address);
uint64_t video_blit_queue_write(uint8_t *state, uint32_t address);
/* One edge of a running queue with no entry in flight: a descriptor fetch edge, the last of
 * which admits the entry. Called first in each tick; true when it used the edge. */
bool video_blit_queue_step(uint8_t *state, bool list_enabled, uint32_t draw_pins);
/* True when the next tick is a queue fetch edge, so it must not be skipped. */
bool video_blit_queue_edge_due(const uint8_t *state);
/* Counts a retired entry and ends the queue if it was the last. False outside a queue. */
bool video_blit_queue_retire(uint8_t *state);
void video_blit_queue_vblank(uint8_t *state, bool list_enabled, uint32_t draw_pins);
void video_blit_queue_release(uint8_t *state);
bool video_blit_queue_status_valid(uint32_t value);
bool video_blit_queue_valid(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
