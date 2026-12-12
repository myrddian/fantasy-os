/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_TIMELINE_TEST_H
#define CONS32_GFX2_TIMELINE_TEST_H

#include "gfx2_draw_test.h"

/* The frame timeline (ABI v22, Inspection): set codes, event words and the reference lists. */

#define SET_WORKING 8u
#define SET_PENDING 10u
#define SET_ACTIVE 12u
#define NO_BAND UINT32_C(0xffffffff)
#define EVENT_WORDS CONS32_GFX_TIMELINE_EVENT_WORDS
#define EVENTS_MAX CONS32_GFX_TIMELINE_EVENTS_MAX

enum { EV_START, EV_DURATION, EV_KIND, EV_INDEX, EV_HEADER, EV_BAND, EV_BYTES, EV_SPANS };
enum { K_FRAME_BASE, K_COMMAND, K_SKIPPED, K_MEM_LATENCY, K_MEM_TRANSFER };

#define TL_UNI0 UINT32_C(0x12010000)
#define TL_LOOP3 UINT32_C(0x04000003)
#define TL_ENDL UINT32_C(0x05000000)
#define TL_RET UINT32_C(0x03000000)

/* The whole event list of a set. */
static inline uint32_t timeline_all(const uint8_t *state, uint32_t set, uint32_t *words,
                                    uint32_t *summary)
{
    return cons32_gfx_timeline(state, set, 0, words, EVENTS_MAX, summary);
}

/* Each event starts where the previous one ends, event 0 at 0, and the last ends at C. Bytes sum
 * to the summary's bytes and the count is the decoded commands plus 3. */
static inline void timeline_contiguous(const uint32_t *words, uint32_t count,
                                       const uint32_t *summary)
{
    assert(count >= 4 && count == summary[6] + 3 && count == summary[7]);
    uint32_t edge = 0;
    uint64_t bytes = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t *event = words + EVENT_WORDS * i;
        assert(event[EV_START] == edge);
        edge += event[EV_DURATION];
        if (event[EV_KIND] != K_MEM_TRANSFER) {
            bytes += event[EV_BYTES];
        }
    }
    assert(edge == summary[2] && bytes == summary[4]);
    assert(summary[5] == 4096 + (summary[4] + 7) / 8);
    assert(summary[2] == 64 + summary[3] + summary[5]);
}

/* List E: a two-word program, ten bands of 48 rows over a 640 x 480 8 bpp VRAM surface at
 * TARGET_BASE, one DRAW of all of it. With a row table, SURF S2 and ROWTAB come first. */
static inline void timeline_list_e(DrawSet *set, bool rowtab)
{
    draw_set_reset(set);
    draw_set_surface(set, 1, TARGET_BASE, SIZE(640, 480), 640, SURFACE_VRAM);
    if (rowtab) {
        draw_set_surface(set, 7, 0x100, SIZE(4, 4), 4, SURFACE_INPUT);
        const uint32_t list[] = {SURF(2, 7), 0x14010102, 0, PROG_BACKDROP, BANDS1, 48,
                                 DRAW,       0,          SIZE(640, 480),   ENDB,   0};
        draw_set_list(set, list, 11);
        return;
    }
    const uint32_t list[] = {PROG_BACKDROP, BANDS1, 48, DRAW, 0, SIZE(640, 480), ENDB, 0};
    draw_set_list(set, list, 8);
}

/* A set with nothing but the list. */
static inline void timeline_plain(DrawSet *set, const uint32_t *list, uint32_t words)
{
    memset(set, 0, sizeof *set);
    draw_set_list(set, list, words);
}

/* FILL, COPY and LINE on two 64 x 64 VRAM surfaces, then END. */
static inline void timeline_transfer_set(DrawSet *draw)
{
    const uint32_t list[] = {FILL << 24 | 33, COPY << 24 | 34, LINE << 24 | 35, 0};
    timeline_plain(draw, list, 4);
    draw_set_surface(draw, 1, TARGET_BASE, SIZE(64, 64), 64, SURFACE_VRAM);
    draw_set_surface(draw, 2, TARGET_BASE + 0x10000, SIZE(64, 64), 64, SURFACE_VRAM);
    const uint32_t fill[16] = {0, 1, 0, 0, 0, 0, SIZE(64, 64), 0x11};
    const uint32_t copy[16] = {1, 2, 0, 0, 0, 0, SIZE(64, 64)};
    const uint32_t line[16] = {0, 2, 0, 0, 0, 0, 0, 9, 0, XY(9, 0)};
    memcpy(draw->slot[33], fill, sizeof fill);
    memcpy(draw->slot[34], copy, sizeof copy);
    memcpy(draw->slot[35], line, sizeof line);
}

/* A fresh machine holding the set in its working banks. */
static inline uint8_t *timeline_machine(const DrawSet *set)
{
    uint8_t *state = gfx2_machine();
    draw_set_put(set, state);
    return state;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
