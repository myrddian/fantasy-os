/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_internal.h"
#include "video_stage.h"

#include <string.h>

/* The frame model of peripherals v14. The model executes a frame atomically at its start; the
 * guest sees it complete on e_vb + C and published at the next vertical blank. Never a V1 engine
 * runs on a V2 machine. */

/* Per-edge step 2. FRAME_REMAINING counts down to the completion edge e_vb + C. */
static void frame_completion(uint8_t *state)
{
    if (gfx2_word(state, GFX2_FRAME_STATE) != GFX2_FRAME_RUNNING) {
        return;
    }
    /* A valid RUNNING frame has 1 or more edges left. Never wrap if state says otherwise. */
    uint32_t remaining = gfx2_word(state, GFX2_FRAME_REMAINING);
    remaining = remaining == 0 ? 0 : remaining - 1;
    gfx2_word_write(state, GFX2_FRAME_REMAINING, remaining);
    if (remaining == 0) {
        gfx2_word_write(state, GFX2_FRAME_STATE, GFX2_FRAME_COMPLETE);
    }
}

/* Toggles a pair's front index when its flip bit is set, then latches a valid pair's pages. */
static void publish_pair(uint8_t *state, const uint8_t *set, uint32_t pair)
{
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    if (!(flags & (GFX2_RASTER_VALID << pair))) {
        return;
    }
    uint32_t front = GFX2_RASTER_FRONT + pair;
    if (flags & (GFX2_RASTER_FLIP << pair)) {
        gfx2_word_write(state, front, gfx2_word(state, front) ^ 1);
    }
    for (uint32_t page = 0; page < 2; page++) {
        uint32_t word = 2 * pair + page;
        gfx2_word_write(state, GFX2_RASTER_PAGE0 + word, gfx2_slot_word(set, 0, word));
    }
    if (pair == 1) {
        gfx2_word_write(state, GFX2_SCENE_SIZE, gfx2_slot_word(set, 0, 4));
    }
}

/* Vertical-blank step 5. A pair that is not valid keeps its binding and scene size. */
static void frame_publication(uint8_t *state)
{
    if (gfx2_word(state, GFX2_FRAME_STATE) != GFX2_FRAME_COMPLETE) {
        return;
    }
    const uint8_t *active = gfx2_set(state, GFX2_ACTIVE);
    publish_pair(state, active, 0);
    publish_pair(state, active, 1);
    gfx2_word_write(state, GFX2_FRAME_PUBLISHED, gfx2_word(state, GFX2_FRAME_PUBLISHED) + 1);
    gfx2_word_write(state, GFX2_FRAME_STATE, GFX2_FRAME_IDLE);
}

/* Activation: the pending set becomes active and the commit state returns to NONE. */
static void activate_pending(uint8_t *state)
{
    memcpy(gfx2_set(state, GFX2_ACTIVE), gfx2_set(state, GFX2_PENDING), CONS32_V2_SET_BYTES);
    memset(gfx2_set(state, GFX2_PENDING), 0, CONS32_V2_SET_BYTES);
    gfx2_word_write(state, GFX2_FRAME_COMMIT, gfx2_word(state, GFX2_COMMIT_SEQ));
    gfx2_word_write(state, GFX2_COMMIT_STATE, GFX2_COMMIT_NONE);
}

/* Vertical-blank step 6, which starts the pending set or restarts the active one. A set S that
 * references a page of an unfinished upload is deferred: DEFERRED is set and nothing else
 * changes (visibility, spec/devices/mmio-v14-upload.md). */
static void frame_start(uint8_t *state)
{
    uint32_t control = gfx2_word(state, GFX2_CONTROL);
    if (gfx2_word(state, GFX2_FRAME_STATE) != GFX2_FRAME_IDLE || (control & GFX2_CONTROL_STOP)) {
        return;
    }
    bool pending = gfx2_word(state, GFX2_COMMIT_STATE) == GFX2_COMMIT_PENDING;
    uint8_t *set = gfx2_set(state, pending ? GFX2_PENDING : GFX2_ACTIVE);
    if (gfx2_upload_blocks(state, set)) {
        gfx2_word_write(state, GFX2_DEFERRED, 1);
        return;
    }
    /* S runs before a pending S is activated: the copies hold the same bytes. Fail closed: a set
     * that does not validate is never run, and nothing changes. A valid machine never holds one
     * (gfx2_state_valid). */
    uint32_t cost = 0;
    if (gfx2_execute(state, set, &cost) != GFX2_VALID) {
        return;
    }
    gfx2_word_write(state, GFX2_DEFERRED, 0);
    if (pending) {
        activate_pending(state);
    }
    gfx2_word_write(state, GFX2_FRAME_STATE, GFX2_FRAME_RUNNING);
    gfx2_word_write(state, GFX2_FRAME_COST, cost);
    gfx2_word_write(state, GFX2_FRAME_REMAINING, cost);
    gfx2_word_write(state, GFX2_FRAME_STARTED, gfx2_word(state, GFX2_FRAME_STARTED) + 1);
    irq_raise(state, IRQ_FRAME_START);
    if (control & GFX2_CONTROL_ONCE) {
        gfx2_word_write(state, GFX2_CONTROL, control | GFX2_CONTROL_STOP);
    }
}

/* The scheduled events the quiet-edge skip must not cross: the completion edge of a RUNNING
 * frame, the end of a copy window and the next upload drain. */
uint32_t gfx2_next_event(const uint8_t *state, uint32_t event)
{
    /* VALIDATING with distance 0 is a COMMIT whose edge has not ticked: the next tick opens the
     * window, so it is an event too. A live run never meets it in a quiet span. */
    uint32_t window = gfx2_word(state, GFX2_COPY_WINDOW);
    if (gfx2_word(state, GFX2_COMMIT_STATE) == GFX2_COMMIT_VALIDATING && window == 0) {
        window = 1;
    }
    if (window != 0 && window < event) {
        event = window;
    }
    if (gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING) {
        uint32_t remaining = gfx2_word(state, GFX2_FRAME_REMAINING);
        event = remaining < event ? remaining : event;
    }
    uint32_t drain = gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN);
    if (drain != 0 && drain < event) {
        event = drain;
    }
    return event;
}

/* Applies quiet edges, which are fewer than the distance to any event. */
void gfx2_advance_quiet(uint8_t *state, uint32_t edges)
{
    uint32_t window = gfx2_word(state, GFX2_COPY_WINDOW);
    if (window != 0) {
        gfx2_word_write(state, GFX2_COPY_WINDOW, window - edges);
    }
    if (gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_RUNNING) {
        gfx2_word_write(state, GFX2_FRAME_REMAINING, gfx2_word(state, GFX2_FRAME_REMAINING) - edges);
    }
    uint32_t drain = gfx2_word(state, GFX2_UPLOAD_NEXT_DRAIN);
    if (drain != 0) {
        gfx2_word_write(state, GFX2_UPLOAD_NEXT_DRAIN, drain - edges);
    }
}

VideoListOwner gfx2_tick(uint8_t *state, bool list_enabled)
{
    /* Step 1 drains before completion and the copy-window end of steps 2 and 3. */
    gfx2_upload_drain(state);
    frame_completion(state);
    gfx2_commit_tick(state);

    uint32_t accumulator = video_read(state, VIDEO_ACCUMULATOR) + VIDEO_REFRESH_HZ;
    if (accumulator < VIDEO_CLOCK_HZ) {
        video_write(state, VIDEO_ACCUMULATOR, accumulator);
        return (VideoListOwner){0};
    }
    video_write(state, VIDEO_ACCUMULATOR, accumulator - VIDEO_CLOCK_HZ);

    /* Step 4. An armed sequencer stage is latched first, as in v12. */
    VideoListOwner published = {0};
    if (list_enabled) {
        published = video_stage_latch(state, video_read(state, VIDEO_FRAME) + 1);
    }
    video_display_latch(state);
    /* While a frame is RUNNING the Display Copper selection is not latched (ruling R5). */
    if (gfx2_word(state, GFX2_FRAME_STATE) != GFX2_FRAME_RUNNING) {
        video_copper_latch_display(state);
    }

    frame_publication(state);
    frame_start(state);

    /* Step 7. */
    video_write(state, VIDEO_FRAME, video_read(state, VIDEO_FRAME) + 1);
    irq_raise(state, IRQ_VBLANK);
    return published;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
