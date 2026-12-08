/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_list_queue.h"

#include "video_internal.h"

#define LIST_QUEUE_LIMIT 256u
#define LIST_QUEUE_PREFIX (LIST_QUEUE_LIMIT * VIDEO_BLIT_DESCRIPTOR_BYTES)

static bool contains(uint32_t base, uint32_t bytes, uint32_t address, uint32_t length)
{
    return address >= base && length <= bytes && address - base <= bytes - length;
}

static uint32_t descriptor_bytes(uint32_t bytes)
{
    return bytes < LIST_QUEUE_PREFIX ? bytes : LIST_QUEUE_PREFIX;
}

static bool descriptor_fits(uint32_t base, uint32_t bytes, uint32_t address)
{
    return (address & 3u) == 0 &&
           contains(base, descriptor_bytes(bytes), address, VIDEO_BLIT_DESCRIPTOR_BYTES);
}

VideoListOwner video_list_queue_owner(const uint8_t *state)
{
    return (VideoListOwner){video_list_read(state, VIDEO_LIST_QUEUE_CHANNEL),
                            video_list_read(state, VIDEO_LIST_QUEUE_GENERATION)};
}

bool video_list_queue_claimed(const uint8_t *state)
{
    return video_list_read(state, VIDEO_LIST_QUEUE_BYTES) != 0;
}

bool video_list_queue_blocks_write(const uint8_t *state, uint32_t address)
{
    uint32_t base = video_list_read(state, VIDEO_LIST_QUEUE_BASE);
    uint32_t bytes = video_list_read(state, VIDEO_LIST_QUEUE_BYTES);
    return address >= base && address - base < bytes;
}

uint64_t video_list_queue_start(uint8_t *state, VideoListOwner owner, uint32_t base, uint32_t bytes,
                                uint32_t first)
{
    if ((base & 3u) || (bytes & 3u) ||
        !contains(CONS32_BLIT_SCRATCH_BASE, CONS32_BLIT_SCRATCH_BYTES, base, bytes) ||
        !descriptor_fits(base, bytes, first)) {
        return BUS_REFUSAL(VALUE);
    }
    if (video_list_queue_claimed(state) || video_blit_status_busy(state)) {
        return BUS_REFUSAL(BUSY);
    }
    video_list_write(state, VIDEO_LIST_QUEUE_CHANNEL, owner.channel);
    video_list_write(state, VIDEO_LIST_QUEUE_GENERATION, owner.generation);
    video_list_write(state, VIDEO_LIST_QUEUE_BASE, base);
    video_list_write(state, VIDEO_LIST_QUEUE_BYTES, bytes);
    return video_blit_queue_write(state, first);
}

bool video_list_queue_descriptor(uint8_t *state, uint32_t address, uint32_t next)
{
    uint32_t base = video_list_read(state, VIDEO_LIST_QUEUE_BASE);
    uint32_t bytes = video_list_read(state, VIDEO_LIST_QUEUE_BYTES);
    uint32_t admitted = video_list_read(state, VIDEO_LIST_QUEUE_ADMITTED);
    return admitted < LIST_QUEUE_LIMIT && descriptor_fits(base, bytes, address) &&
           (next == 0 || (admitted + 1 < LIST_QUEUE_LIMIT && descriptor_fits(base, bytes, next)));
}

static enum video_surface operand_surface(const uint8_t *state, enum video_extension_word word)
{
    uint32_t offset;
    return video_surface_resolve(state, video_extension_read(state, word), &offset);
}

static bool uses_source(uint32_t operation)
{
    return operation != VIDEO_BLIT_FILL && operation != VIDEO_BLIT_LINE;
}

bool video_list_blit_pinned(const uint8_t *state, uint32_t operation, uint32_t pins)
{
    if (pins == 0) {
        return false;
    }
    enum video_surface destination = operand_surface(state, VIDEO_BLIT_DST);
    enum video_surface source =
        uses_source(operation) ? operand_surface(state, VIDEO_BLIT_SRC) : VIDEO_SURFACE_NONE;
    return (((1u << destination) | (1u << source)) & pins) != 0;
}

static bool queue_surface(const uint8_t *state, enum video_extension_word word,
                          VideoBlitOperand operand, uint32_t width, uint32_t height,
                          bool destination)
{
    uint32_t address = video_extension_read(state, word);
    uint32_t offset;
    enum video_surface surface = video_surface_resolve(state, address, &offset);
    if (surface == VIDEO_SURFACE_NONE || surface == VIDEO_SURFACE_640_DIRECT ||
        surface == VIDEO_SURFACE_1024_DIRECT) {
        return false;
    }
    if (surface != VIDEO_SURFACE_SCRATCH) {
        return true;
    }
    uint32_t base = video_list_read(state, VIDEO_LIST_QUEUE_BASE);
    uint32_t bytes = video_list_read(state, VIDEO_LIST_QUEUE_BYTES);
    if (!contains(base, bytes, address, 1)) {
        return false;
    }
    if (width == 0 || height == 0) {
        return true;
    }
    uint32_t first = CONS32_BLIT_SCRATCH_BASE + operand.offset;
    uint32_t prefix = destination ? descriptor_bytes(bytes) : 0;
    /* The geometry check already bounded the whole operand inside scratch. */
    uint32_t footprint = (height - 1) * operand.stride + width;
    return contains(base + prefix, bytes - prefix, first, footprint);
}

bool video_list_queue_operands(const uint8_t *state, const VideoBlit *blit)
{
    bool source = uses_source(blit->operation);
    return (!source || queue_surface(state, VIDEO_BLIT_SRC, blit->source,
                                     video_blit_source_width(blit), blit->height, false)) &&
           queue_surface(state, VIDEO_BLIT_DST, blit->destination, blit->width, blit->height, true);
}

void video_list_queue_clear(uint8_t *state)
{
    for (uint32_t i = VIDEO_LIST_QUEUE_CHANNEL; i <= VIDEO_LIST_QUEUE_ORPHAN; i++) {
        video_list_write(state, i, 0);
    }
}

void video_list_queue_orphan(uint8_t *state)
{
    if (!video_list_queue_claimed(state)) {
        return;
    }
    video_blit_queue_release(state);
    if (video_blit_status_busy(state)) {
        video_list_write(state, VIDEO_LIST_QUEUE_CHANNEL, 0);
        video_list_write(state, VIDEO_LIST_QUEUE_GENERATION, 0);
        video_list_write(state, VIDEO_LIST_QUEUE_ORPHAN, 1);
    } else {
        video_list_queue_clear(state);
    }
}

bool video_list_queue_valid(const uint8_t *state)
{
    VideoListOwner owner = video_list_queue_owner(state);
    uint32_t base = video_list_read(state, VIDEO_LIST_QUEUE_BASE);
    uint32_t bytes = video_list_read(state, VIDEO_LIST_QUEUE_BYTES);
    uint32_t admitted = video_list_read(state, VIDEO_LIST_QUEUE_ADMITTED);
    uint32_t orphan = video_list_read(state, VIDEO_LIST_QUEUE_ORPHAN);
    if (bytes == 0) {
        return owner.channel == 0 && owner.generation == 0 && base == 0 && admitted == 0 &&
               orphan == 0;
    }
    if ((base & 3u) || (bytes & 3u) ||
        !contains(CONS32_BLIT_SCRATCH_BASE, CONS32_BLIT_SCRATCH_BYTES, base, bytes) ||
        !descriptor_fits(base, bytes, video_read(state, VIDEO_BLIT_QUEUE)) ||
        admitted > LIST_QUEUE_LIMIT || orphan > 1 || !video_blit_status_busy(state)) {
        return false;
    }
    uint32_t next = video_read(state, VIDEO_BLIT_QUEUE_NEXT);
    if (next != 0 && (admitted >= LIST_QUEUE_LIMIT || !descriptor_fits(base, bytes, next))) {
        return false;
    }
    uint32_t status = video_read(state, VIDEO_BLIT_QUEUE_STATUS);
    uint32_t retired = status >> 16;
    bool running = video_extension_read(state, VIDEO_BLIT_REMAINING) != 0;
    if (admitted != retired + running || !(status & 1u)) {
        return false;
    }
    return orphan ? owner.channel == 0 && owner.generation == 0 && running && (status & 4u)
                  : owner.channel >= 1 && owner.channel <= 4 && owner.generation != 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
