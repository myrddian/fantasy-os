/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TIMELINE_DETAIL_TEST_H
#define CONS32_GFX2_TIMELINE_DETAIL_TEST_H

#include "gfx2_timeline_test.h"

/* Level 2 of the frame timeline (ABI v22, Inspection): span words and kinds. */

#define SPAN_WORDS CONS32_GFX_TIMELINE_SPAN_WORDS
#define SPANS_MAX CONS32_GFX_TIMELINE_SPANS_MAX
#define PLACE(row, group) ((uint32_t)(row) << 16 | (uint32_t)(group))

enum { SP_START, SP_DURATION, SP_KIND, SP_PLACE };
enum { S_DECODE = 1, S_SETUP, S_ROW, S_GROUP, S_PAD, S_ROWS, S_MOVE, S_STEPS };

/* Every span of an event. */
static inline uint32_t detail_all(const uint8_t *state, uint32_t set, uint32_t event,
                                  uint32_t *words)
{
    return cons32_gfx_timeline_detail(state, set, event, 0, words, SPANS_MAX);
}

static inline void assert_span(const uint32_t *words, uint32_t index, uint32_t start,
                               uint32_t duration, uint32_t kind, uint32_t place)
{
    const uint32_t *span = words + SPAN_WORDS * index;
    assert(span[SP_START] == start && span[SP_DURATION] == duration);
    assert(span[SP_KIND] == kind && span[SP_PLACE] == place);
}

/* The spans abut, the first starts at 4 x start and the last ends at 4 x (start + duration). */
static inline void assert_tiles(const uint32_t *spans, uint32_t count, const uint32_t *event)
{
    uint32_t quarter = 4 * event[EV_START];
    for (uint32_t i = 0; i < count; i++) {
        assert(spans[SPAN_WORDS * i + SP_START] == quarter);
        quarter += spans[SPAN_WORDS * i + SP_DURATION];
    }
    assert(quarter == 4 * (event[EV_START] + event[EV_DURATION]));
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
