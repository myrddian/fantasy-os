/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit.h"

#include "video_internal.h"

typedef struct {
    VideoBlitOperand operand;
    uint32_t xy;
} BlitInput;

uint32_t video_blit_raster_width(enum video_surface surface)
{
    if (surface >= VIDEO_SURFACE_640_DIRECT && surface <= VIDEO_SURFACE_640_PAGE1) {
        return CONS32_SCREEN_WIDTH;
    }
    if (surface >= VIDEO_SURFACE_1024_DIRECT && surface <= VIDEO_SURFACE_1024_PAGE1) {
        return CONS32_HIRES_WIDTH;
    }
    return 0;
}

/* A stride may occupy all 32 bits, so keep the last-row calculation wider. */
static uint64_t rectangle_end(VideoBlitOperand operand, uint32_t width, uint32_t height)
{
    return operand.offset + (uint64_t)(height - 1) * operand.stride + width;
}

bool video_blit_operand_fits(VideoBlitOperand operand, uint32_t width, uint32_t height)
{
    if (!width || width > CONS32_HIRES_WIDTH || !height || height > CONS32_HIRES_HEIGHT ||
        operand.stride < width) {
        return false;
    }

    uint32_t row_width = video_blit_raster_width(operand.surface);
    if (row_width &&
        (operand.stride != row_width || operand.offset % row_width + width > row_width)) {
        return false;
    }
    return rectangle_end(operand, width, height) <= video_surface_region(operand.surface).bytes;
}

bool video_blit_overlap(const VideoBlit *blit)
{
    if (blit->source.surface != blit->destination.surface) {
        return false;
    }
    return blit->source.offset < rectangle_end(blit->destination, blit->width, blit->height) &&
           blit->destination.offset <
               rectangle_end(blit->source, video_blit_source_width(blit), blit->height);
}

bool video_blit_overlap_refused(const VideoBlit *blit)
{
    bool ordered = blit->operation != VIDEO_BLIT_EXPAND &&
                   blit->source.stride == blit->destination.stride;
    return !ordered && video_blit_overlap(blit);
}

static BlitInput read_input(const uint8_t *state, bool destination)
{
    uint32_t address = video_extension_read(state, destination ? VIDEO_BLIT_DST : VIDEO_BLIT_SRC);
    BlitInput input = {0};
    input.operand.surface = video_surface_resolve(state, address, &input.operand.offset);
    input.xy = video_extension_read(state, destination ? VIDEO_BLIT_DST_XY : VIDEO_BLIT_SRC_XY);
    input.operand.stride =
        video_extension_read(state, destination ? VIDEO_BLIT_DST_STRIDE : VIDEO_BLIT_SRC_STRIDE);
    return input;
}

static bool input_format_valid(BlitInput input, uint32_t width)
{
    if (video_blit_raster_width(input.operand.surface)) {
        return input.operand.offset == 0 && input.operand.stride == 0;
    }
    return input.xy == 0 && input.operand.stride >= width;
}

static Video_Box clip_operand(Video_Box box, BlitInput input)
{
    uint32_t width = video_blit_raster_width(input.operand.surface);
    if (width == 0) {
        return box;
    }

    uint32_t height = video_surface_region(input.operand.surface).bytes / width;
    int32_t x = video_signed_halfword(input.xy);
    int32_t y = video_signed_halfword(input.xy >> 16);
    return video_intersect(box, (Video_Box){-x, -y, (int32_t)width - x, (int32_t)height - y});
}

static bool resolve_operand(BlitInput input, Video_Box box, VideoBlitOperand *resolved)
{
    uint32_t stride = video_blit_raster_width(input.operand.surface);
    int32_t x = box.left;
    int32_t y = box.top;
    if (stride == 0) {
        stride = input.operand.stride;
    } else {
        x += video_signed_halfword(input.xy);
        y += video_signed_halfword(input.xy >> 16);
    }

    uint64_t offset = input.operand.offset + (uint64_t)y * stride + (uint32_t)x;
    if (offset >= video_surface_region(input.operand.surface).bytes) {
        return false;
    }
    *resolved = (VideoBlitOperand){input.operand.surface, (uint32_t)offset, stride};
    return video_blit_operand_fits(*resolved, (uint32_t)(box.right - box.left),
                                   (uint32_t)(box.bottom - box.top));
}

static bool destination_sealed(const uint8_t *state, enum video_surface surface)
{
    uint32_t pending = video_extension_read(state, VIDEO_BUFFER_PENDING);
    uint32_t width = video_blit_raster_width(surface);
    if (width == 0) {
        return false;
    }
    return (pending & (1u << (width == CONS32_HIRES_WIDTH))) != 0;
}

/* Expand's retained source starts at the byte holding the first retained column. The bits that
 * precede it in that byte are the shift, and the width in bytes covers them. */
static bool resolve_source(BlitInput input, Video_Box box, VideoBlit *blit)
{
    if (blit->operation != VIDEO_BLIT_EXPAND) {
        return resolve_operand(input, box, &blit->source);
    }

    blit->source_shift = (uint8_t)(box.left & 7);
    int32_t first = box.left >> 3;
    Video_Box bytes = {first, box.top, first + (int32_t)video_blit_source_width(blit), box.bottom};
    return resolve_operand(input, bytes, &blit->source);
}

/* A line's extent is the whole draw page, or for a raw destination the BLIT_SIZE rectangle at
 * BLIT_DST with BLIT_DST_STRIDE (ruling B-R9). BLIT_DST_XY is the start point in that extent either
 * way. The source registers are ignored, and a line cannot overlap anything. */
static bool resolve_line_extent(const uint8_t *state, BlitInput input, VideoBlit *blit)
{
    uint32_t width = video_blit_raster_width(input.operand.surface);
    if (width != 0) {
        blit->destination = (VideoBlitOperand){input.operand.surface, 0, width};
        blit->width = width;
        blit->height = video_surface_region(input.operand.surface).bytes / width;
        return input.operand.offset == 0 && input.operand.stride == 0;
    }

    uint32_t size = video_extension_read(state, VIDEO_BLIT_SIZE);
    blit->destination = input.operand;
    blit->width = size & 0xffff;
    blit->height = size >> 16;
    return video_blit_operand_fits(blit->destination, blit->width, blit->height);
}

static enum video_blit_result resolve_line(const uint8_t *state, VideoBlit *blit)
{
    BlitInput destination = read_input(state, true);
    enum video_surface surface = destination.operand.surface;
    if (surface == VIDEO_SURFACE_NONE || surface == VIDEO_SURFACE_640_DIRECT ||
        surface == VIDEO_SURFACE_1024_DIRECT) {
        return VIDEO_BLIT_INVALID_SURFACE;
    }
    if (!resolve_line_extent(state, destination, blit)) {
        return VIDEO_BLIT_INVALID_GEOMETRY;
    }

    blit->line_start = destination.xy;
    blit->line_end = video_read(state, VIDEO_BLIT_END_XY);
    if (destination_sealed(state, surface)) {
        return VIDEO_BLIT_DESTINATION_SEALED;
    }
    return VIDEO_BLIT_ACCEPTED;
}

enum video_blit_result video_blit_resolve(const uint8_t *state, VideoBlit *blit)
{
    if (blit->operation == VIDEO_BLIT_LINE) {
        return resolve_line(state, blit);
    }
    bool copy = blit->operation != VIDEO_BLIT_FILL;
    BlitInput source = {0};
    if (copy) {
        source = read_input(state, false);
    }
    BlitInput destination = read_input(state, true);
    enum video_surface surface = destination.operand.surface;
    bool expand = blit->operation == VIDEO_BLIT_EXPAND;
    if ((copy && source.operand.surface == VIDEO_SURFACE_NONE) ||
        (expand && video_blit_raster_width(source.operand.surface)) || surface == VIDEO_SURFACE_NONE ||
        surface == VIDEO_SURFACE_640_DIRECT || surface == VIDEO_SURFACE_1024_DIRECT) {
        return VIDEO_BLIT_INVALID_SURFACE;
    }

    uint32_t size = video_extension_read(state, VIDEO_BLIT_SIZE);
    uint32_t width = size & 0xffff;
    uint32_t height = size >> 16;
    uint32_t source_width = expand ? (width + 7) / 8 : width;
    if (!width || width > CONS32_HIRES_WIDTH || !height || height > CONS32_HIRES_HEIGHT ||
        (copy && !input_format_valid(source, source_width)) ||
        !input_format_valid(destination, width)) {
        return VIDEO_BLIT_INVALID_GEOMETRY;
    }

    Video_Box box = {0, 0, (int32_t)width, (int32_t)height};
    box = clip_operand(clip_operand(box, source), destination);
    if (box.left < box.right && box.top < box.bottom) {
        blit->width = (uint32_t)(box.right - box.left);
        blit->height = (uint32_t)(box.bottom - box.top);
        if ((copy && !resolve_source(source, box, blit)) ||
            !resolve_operand(destination, box, &blit->destination)) {
            return VIDEO_BLIT_INVALID_GEOMETRY;
        }
        if (video_blit_overlap_refused(blit)) {
            return VIDEO_BLIT_INVALID_OVERLAP;
        }
    }

    if (destination_sealed(state, surface)) {
        return VIDEO_BLIT_DESTINATION_SEALED;
    }
    return VIDEO_BLIT_ACCEPTED;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
