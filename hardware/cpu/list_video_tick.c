/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_video.h"

#include "../devices/video_internal.h"
#include "../devices/video_list_queue.h"
#include "../devices/video_stage.h"
#include "list_internal.h"
#include "list_system_console.h"

#include <stddef.h>

enum queue_terminal_intent { QUEUE_DONE, QUEUE_CANCELLED, QUEUE_ERROR };

static ListChannel *owner_channel(ListEngine *engine, VideoListOwner owner)
{
    if (owner.channel == 0 || owner.channel > LIST_CHANNEL_COUNT) {
        return NULL;
    }
    ListChannel *channel = &engine->channels[owner.channel - 1];
    return channel->generation == owner.generation ? channel : NULL;
}

static void queue_before_tick(ListEngine *engine, uint8_t *state)
{
    VideoListOwner owner = video_list_queue_owner(state);
    if (owner.channel == 0) {
        return;
    }
    ListChannel *channel = owner_channel(engine, owner);
    if (channel == NULL) {
        video_list_queue_orphan(state);
        return;
    }
    if (list_channel_active(channel)) {
        return;
    }
    uint32_t terminal = channel->state;
    if (terminal != LIST_DONE) {
        video_blit_queue_release(state);
    }
    if (!video_blit_status_busy(state)) {
        return;
    }
    channel->terminal_intent = terminal == LIST_DONE        ? QUEUE_DONE
                               : terminal == LIST_CANCELLED ? QUEUE_CANCELLED
                                                            : QUEUE_ERROR;
    uint32_t event = terminal == LIST_DONE        ? LIST_EVENT_DONE
                     : terminal == LIST_CANCELLED ? LIST_EVENT_CANCELLED
                                                  : LIST_EVENT_ERROR;
    channel->events &= ~event;
    channel->state = LIST_DRAINING;
    channel->phase = LIST_PHASE_QUEUE_DRAIN;
}

static void queue_after_tick(ListEngine *engine, uint8_t *state)
{
    if (!video_list_queue_claimed(state) || video_blit_status_busy(state)) {
        return;
    }
    VideoListOwner owner = video_list_queue_owner(state);
    ListChannel *channel = owner_channel(engine, owner);
    uint32_t result = video_read(state, VIDEO_BLIT_QUEUE_STATUS) >> 4 & 0xf;
    uint32_t address = video_read(state, VIDEO_BLIT_QUEUE);
    video_list_queue_clear(state);
    if (channel == NULL || !list_channel_active(channel)) {
        return;
    }
    uint32_t index = owner.channel - 1;
    if (result != VIDEO_BLIT_ACCEPTED) {
        list_terminal(engine, index, LIST_ERROR, LIST_QUEUE, address);
    } else if (channel->phase == LIST_PHASE_QUEUE_DRAIN) {
        uint32_t intent = channel->terminal_intent;
        uint32_t terminal = intent == QUEUE_DONE        ? LIST_DONE
                            : intent == QUEUE_CANCELLED ? LIST_CANCELLED
                                                        : LIST_ERROR;
        list_terminal(engine, index, terminal, channel->error, channel->error_address);
    }
}

static void reconcile_stage(ListEngine *engine, uint8_t *state)
{
    VideoListOwner owner = video_stage_owner(state);
    ListChannel *channel = owner_channel(engine, owner);
    if (owner.channel != 0 && (channel == NULL || !list_channel_active(channel) ||
                               channel->phase == LIST_PHASE_QUEUE_DRAIN)) {
        video_stage_clear(state);
    }
}

void list_video_before_tick(ListEngine *engine, uint8_t *state)
{
    reconcile_stage(engine, state);
    queue_before_tick(engine, state);
}

static void arm_stage(ListEngine *engine, uint8_t *state, uint32_t index, uint32_t frame)
{
    ListChannel *channel = &engine->channels[index];
    uint32_t target = channel->pair[1];
    uint32_t distance = target - frame;
    VideoListOwner owner = {index + 1, channel->generation};
    VideoListOwner current = video_stage_owner(state);
    uint32_t error = 0;
    if (!video_list_owner_matches(owner, current)) {
        error = current.channel != 0 ? LIST_BUSY : LIST_INVALID;
    } else if (!video_stage_complete(state)) {
        error = LIST_INVALID;
    } else if (distance == 0 || distance > UINT32_C(0x7fffffff)) {
        error = LIST_LATE;
    } else if (list_console_glyph_claimed(engine) ||
               (video_stage_enables_glyph(state) && list_video_glyph_claimed(engine))) {
        error = LIST_BUSY;
    }
    if (error != 0) {
        list_terminal(engine, index, LIST_ERROR, error, LIST_STAGE_BASE);
    } else {
        video_stage_arm(state, target);
        channel->state = LIST_ARMED;
    }
}

void list_video_after_tick(ListEngine *engine, uint8_t *state, VideoListOwner published)
{
    ListChannel *channel = owner_channel(engine, published);
    if (channel != NULL && channel->phase == LIST_PHASE_PUBLISH && channel->state == LIST_ARMED) {
        channel->events |= LIST_EVENT_PUBLISHED;
        list_next(channel, channel->pc + 1);
    }
    queue_after_tick(engine, state);
    uint32_t frame = video_read(state, VIDEO_FRAME);
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        channel = &engine->channels[i];
        if (channel->phase == LIST_PHASE_PUBLISH && channel->state != LIST_ARMED) {
            arm_stage(engine, state, i, frame);
        }
    }
    reconcile_stage(engine, state);
    /* A refused arm can terminate a list whose earlier queue is still in flight. */
    queue_before_tick(engine, state);
    queue_after_tick(engine, state);
}

void list_video_reset(uint8_t *state)
{
    video_stage_clear(state);
    video_list_queue_orphan(state);
}

static bool owner_active(const ListEngine *engine, VideoListOwner owner)
{
    if (owner.channel == 0) {
        return true;
    }
    const ListChannel *channel = &engine->channels[owner.channel - 1];
    return channel->generation == owner.generation && list_channel_active(channel) &&
           (channel->config.authority & LIST_GRAPHICS) != 0;
}

static bool stage_owner_valid(const ListEngine *engine, const uint8_t *state)
{
    VideoListOwner owner = video_stage_owner(state);
    if (!owner_active(engine, owner)) {
        return false;
    }
    if (owner.channel == 0) {
        return true;
    }
    const ListChannel *channel = &engine->channels[owner.channel - 1];
    bool armed = video_list_read(state, VIDEO_LIST_STAGE_ARMED) != 0;
    uint32_t target = video_list_read(state, VIDEO_LIST_STAGE_TARGET);
    uint32_t distance = target - video_read(state, VIDEO_FRAME);
    if (!armed) {
        return channel->phase != LIST_PHASE_PUBLISH && channel->phase != LIST_PHASE_QUEUE_DRAIN;
    }
    return channel->phase == LIST_PHASE_PUBLISH && channel->state == LIST_ARMED &&
           list_opcode(channel->pair[0]) == LIST_PUBLISH && target == channel->pair[1] &&
           distance != 0 && distance <= UINT32_C(0x7fffffff) &&
           (!video_stage_enables_glyph(state) || !list_video_glyph_claimed(engine));
}

static bool queue_owner_valid(const ListEngine *engine, const uint8_t *state)
{
    VideoListOwner owner = video_list_queue_owner(state);
    if (!owner_active(engine, owner)) {
        return false;
    }
    if (owner.channel == 0) {
        return true;
    }
    const ListChannel *channel = &engine->channels[owner.channel - 1];
    uint32_t status = video_read(state, VIDEO_BLIT_QUEUE_STATUS);
    if (channel->config.graphics_base != video_list_read(state, VIDEO_LIST_QUEUE_BASE) ||
        channel->config.graphics_bytes != video_list_read(state, VIDEO_LIST_QUEUE_BYTES)) {
        return false;
    }
    if (channel->phase != LIST_PHASE_QUEUE_DRAIN) {
        return (status & 4u) == 0;
    }
    return channel->state == LIST_DRAINING && channel->terminal_intent <= QUEUE_ERROR &&
           ((channel->terminal_intent == QUEUE_DONE) == ((status & 4u) == 0));
}

bool list_video_state_valid(const ListEngine *engine, const uint8_t *state)
{
    if (!video_stage_valid(state) || !video_list_queue_valid(state) ||
        !list_video_claims_valid(engine, state) || !stage_owner_valid(engine, state) ||
        !queue_owner_valid(engine, state)) {
        return false;
    }
    VideoListOwner stage = video_stage_owner(state);
    VideoListOwner queue = video_list_queue_owner(state);
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        const ListChannel *channel = &engine->channels[i];
        if ((channel->phase == LIST_PHASE_PUBLISH && stage.channel != i + 1) ||
            (channel->phase == LIST_PHASE_QUEUE_DRAIN && queue.channel != i + 1)) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
