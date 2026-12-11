/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_timeline.h"

#include <stdlib.h>
#include <string.h>

/* Level 1 of the frame timeline: one event per decoded command between FRAME_BASE and the two
 * memory spans (rulings F5-F9). The cost of an event is the change in cp->cost across one walker
 * step, so this file holds no per-opcode cost of its own (ruling F2). */

/* The bank-set codes of cons32_gfx_read's list banks. */
enum { SET_WORKING = 8, SET_PENDING = 10, SET_ACTIVE = 12 };

const uint8_t *gfx2_timeline_set(const uint8_t *state, uint32_t set)
{
    if (!graphics_is_v2(state)) {
        return NULL;
    }
    uint32_t commit = gfx2_word(state, GFX2_COMMIT_STATE);
    switch (set) {
    case SET_WORKING:
        return gfx2_set_const(state, GFX2_WORKING);
    case SET_PENDING:
        if (commit != GFX2_COMMIT_VALIDATING && commit != GFX2_COMMIT_PENDING) {
            return NULL;
        }
        return gfx2_set_const(state, GFX2_PENDING);
    case SET_ACTIVE:
        return gfx2_set_const(state, GFX2_ACTIVE);
    default:
        return NULL;
    }
}

/* The running position of a walk: the next ordinal and start edge, and the event being built. */
typedef struct {
    Gfx2TimelineSink *sink;
    void *context;
    const uint8_t *set;
    uint32_t ordinal, edge;
    Gfx2TimelineEvent event;
} Emitter;

/* Builds the next event, which starts where the last one ended, and hands it to the sink. A
 * command or skipped event carries its list word as its header; the frame spans carry 0. */
static bool emit(Emitter *out, const Gfx2Cp *before, uint32_t kind, uint32_t duration,
                 uint32_t index, uint64_t bytes)
{
    Gfx2TimelineEvent *event = &out->event;
    bool command = kind == GFX2_TL_COMMAND || kind == GFX2_TL_SKIPPED;
    event->before = *before;
    event->ordinal = out->ordinal++;
    event->start = out->edge;
    event->duration = duration;
    event->kind = kind;
    event->index = index;
    event->header = command ? gfx2_list_word(out->set, index) : 0;
    event->bytes = bytes;
    out->edge += duration;
    return out->sink(out->context, event);
}

/* One walker step as its event, and a SKIPZ that skipped as a second event for the skipped
 * command: it was decoded and counted but costs nothing (ruling F8). The set validated, so the
 * step cannot refuse; a refusal here is a model fault, as in gfx2_execute. */
static bool step_events(Emitter *out, Gfx2Cp *cp, const uint8_t *state)
{
    Gfx2Cp before = *cp;
    if (gfx2_walk_step(cp, state) != GFX2_VALID) {
        abort();
    }
    uint32_t duration = (uint32_t)(cp->cost - before.cost);
    if (!emit(out, &before, GFX2_TL_COMMAND, duration, before.index, cp->bytes - before.bytes)) {
        return false;
    }
    if (cp->decoded - before.decoded == 2 &&
        !emit(out, cp, GFX2_TL_SKIPPED, 0, before.index + 1, 0)) {
        return false;
    }
    cp->index = cp->next;
    return true;
}

static void fill_summary(uint32_t *summary, const Gfx2Cp *cp, const Emitter *out,
                         uint32_t index)
{
    uint64_t transfer = (cp->bytes + GFX2_R_MIN - 1) / GFX2_R_MIN;
    summary[GFX2_TL_REPORTED] = index;
    summary[GFX2_TL_COST] = out->edge;
    summary[GFX2_TL_COMMANDS_COST] = (uint32_t)cp->cost;
    summary[GFX2_TL_TOTAL_BYTES] = (uint32_t)cp->bytes;
    summary[GFX2_TL_MEMORY] = (uint32_t)(GFX2_L_FRAME + transfer);
    summary[GFX2_TL_DECODED] = cp->decoded;
    summary[GFX2_TL_EVENTS] = out->ordinal;
}

/* The walk is bounded: the set validated, so it ends within COMMAND_CAP steps and C fits 32 bits.
 * The last span must end at the C the pre-pass reported. A valid set reports the list index of
 * the END that ended it (the last command event), where gfx2_validate's index is one past it. */
uint32_t gfx2_timeline_walk(const uint8_t *state, const uint8_t *set, Gfx2TimelineSink *sink,
                            void *context, uint32_t *summary)
{
    memset(summary, 0, 4 * CONS32_GFX_TIMELINE_SUMMARY_WORDS);
    uint32_t cost = 0;
    uint32_t index = 0;
    uint32_t code = gfx2_validate(set, state, &cost, &index);
    if (code != GFX2_VALID) {
        summary[GFX2_TL_CODE] = code;
        summary[GFX2_TL_REPORTED] = index;
        return 0;
    }
    Emitter out = {.sink = sink, .context = context, .set = set};
    Gfx2Cp cp;
    gfx2_cp_reset(&cp, set);
    if (!emit(&out, &cp, GFX2_TL_FRAME_BASE, GFX2_FRAME_BASE, 0, 0)) {
        return 0;
    }
    while (!cp.ended) {
        if (!step_events(&out, &cp, state)) {
            return 0;
        }
    }
    uint32_t end = out.event.index;
    uint32_t transfer = (uint32_t)((cp.bytes + GFX2_R_MIN - 1) / GFX2_R_MIN);
    if (!emit(&out, &cp, GFX2_TL_MEM_LATENCY, GFX2_L_FRAME, 0, 0) ||
        !emit(&out, &cp, GFX2_TL_MEM_TRANSFER, transfer, 0, cp.bytes)) {
        return 0;
    }
    if (out.edge != cost) {
        abort(); /* The spans do not sum to C: a model fault (ruling F2). */
    }
    fill_summary(summary, &cp, &out, end);
    return out.ordinal;
}

/* The caller's window: events first to first + capacity - 1. */
typedef struct {
    uint32_t first, capacity;
    uint32_t *words;
} Window;

/* An event as its eight ABI words. The band is the one open before the command ran (ruling F9).
 * Word 7, the detail span count, is level 2's and stays 0 here. */
static bool window_sink(void *context, const Gfx2TimelineEvent *event)
{
    Window *window = context;
    if (event->ordinal < window->first || event->ordinal - window->first >= window->capacity) {
        return true;
    }
    uint32_t offset = CONS32_GFX_TIMELINE_EVENT_WORDS * (event->ordinal - window->first);
    uint32_t *words = window->words + offset;
    const Gfx2Band *band = &event->before.band;
    words[GFX2_TL_START] = event->start;
    words[GFX2_TL_DURATION] = event->duration;
    words[GFX2_TL_KIND] = event->kind;
    words[GFX2_TL_INDEX] = event->index;
    words[GFX2_TL_HEADER] = event->header;
    words[GFX2_TL_BAND] = band->open ? band->index : GFX2_TL_NO_BAND;
    words[GFX2_TL_BYTES] = (uint32_t)event->bytes;
    words[GFX2_TL_SPANS] = 0;
    return true;
}

uint32_t cons32_gfx_timeline(const uint8_t *state, uint32_t set, uint32_t first, uint32_t *words,
                             uint32_t capacity, uint32_t *summary)
{
    memset(summary, 0, 4 * CONS32_GFX_TIMELINE_SUMMARY_WORDS);
    const uint8_t *bank = gfx2_timeline_set(state, set);
    if (bank == NULL) {
        return 0;
    }
    Window window = {first, words == NULL ? 0 : capacity, words};
    return gfx2_timeline_walk(state, bank, window_sink, &window, summary);
}

typedef struct {
    uint32_t ordinal;
    Gfx2TimelineEvent *event;
    bool found;
} Seek;

static bool seek_sink(void *context, const Gfx2TimelineEvent *event)
{
    Seek *seek = context;
    if (event->ordinal != seek->ordinal) {
        return true;
    }
    *seek->event = *event;
    seek->found = true;
    return false;
}

bool gfx2_timeline_seek(const uint8_t *state, const uint8_t *set, uint32_t ordinal,
                        Gfx2TimelineEvent *event)
{
    if (set == NULL) {
        return false;
    }
    Seek seek = {ordinal, event, false};
    uint32_t summary[CONS32_GFX_TIMELINE_SUMMARY_WORDS];
    (void)gfx2_timeline_walk(state, set, seek_sink, &seek, summary);
    return seek.found && event->kind != GFX2_TL_MEM_LATENCY &&
           event->kind != GFX2_TL_MEM_TRANSFER;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
