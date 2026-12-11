/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TIMELINE_H
#define CONS32_GFX2_TIMELINE_H

#include "gfx2_cp.h"

/* The frame timeline (ABI v22, Inspection; plan rulings F1-F9). It is computed on demand: each
 * call re-walks a set with no memory attached, one command at a time, and reads the walker's own
 * charge across each step. Nothing is stored and nothing is written but caller buffers. */

/* Event kinds (event word 2). */
enum gfx2_timeline_kind {
    GFX2_TL_FRAME_BASE,
    GFX2_TL_COMMAND,
    GFX2_TL_SKIPPED,
    GFX2_TL_MEM_LATENCY,
    GFX2_TL_MEM_TRANSFER
};

/* The eight words of an event. */
enum gfx2_timeline_event_word {
    GFX2_TL_START,
    GFX2_TL_DURATION,
    GFX2_TL_KIND,
    GFX2_TL_INDEX,
    GFX2_TL_HEADER,
    GFX2_TL_BAND,
    GFX2_TL_BYTES,
    GFX2_TL_SPANS
};

/* The eight summary words. */
enum gfx2_timeline_summary_word {
    GFX2_TL_CODE,
    GFX2_TL_REPORTED,
    GFX2_TL_COST,
    GFX2_TL_COMMANDS_COST,
    GFX2_TL_TOTAL_BYTES,
    GFX2_TL_MEMORY,
    GFX2_TL_DECODED,
    GFX2_TL_EVENTS
};

#define GFX2_TL_NO_BAND UINT32_C(0xffffffff)

/* One event, the cursor Task 2's detail starts from: its ordinal, its start edge and duration in
 * edges, its kind, list index, header and the bytes it added, and the CP state before it ran.
 * For FRAME_BASE that is the reset state; for a SKIPPED event it is the state after its SKIPZ;
 * the memory spans carry the state at END. */
typedef struct {
    Gfx2Cp before;
    uint32_t ordinal, start, duration, kind, index, header;
    uint64_t bytes;
} Gfx2TimelineEvent;

/* Receives each event in order; returns false to stop the walk. */
typedef bool Gfx2TimelineSink(void *context, const Gfx2TimelineEvent *event);

/* The bank set a set code names (8 working, 10 pending, 12 active), or NULL on a V1 array, for
 * another code, and for the pending set while no commit is VALIDATING or PENDING (ruling F3). */
const uint8_t *gfx2_timeline_set(const uint8_t *state, uint32_t set);

/* Validates the set, then yields its events to the sink in order and fills the eight summary
 * words. A set that does not validate yields nothing: the summary holds its code and index and
 * zeros (ruling F4). Returns the event count, or 0 on a refusal or when the sink stopped. */
uint32_t gfx2_timeline_walk(const uint8_t *state, const uint8_t *set, Gfx2TimelineSink *sink,
                            void *context, uint32_t *summary);

/* The event with that ordinal and the CP state before it ran: false past the last command event
 * (the memory spans included) or on a set that is NULL or does not validate. */
bool gfx2_timeline_seek(const uint8_t *state, const uint8_t *set, uint32_t ordinal,
                        Gfx2TimelineEvent *event);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
