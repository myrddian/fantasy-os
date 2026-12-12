/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* What raw lists name, for g2_asset_free (spec/abi/libg2-v1.md#raw-list-mode): the VRAM surfaces
 * of slots 1 to 31, the slots whose surfaces a set's upload locks take (upload ruling U2). Two
 * lists can still touch memory, as two frames can (v2_flight.c): the newest accepted one and the
 * one it replaced, which stays in force until the newest starts and whose frame may still run. */

#define WORD3_VALID 0x80000000u
#define WORD3_SPACE_ROLE 0x7070u /* the space, VRAM when 0, and the display role, none when 0 */

typedef struct {
    uint32_t base, size, stride, word3;
} RawSurface;

typedef struct {
    RawSurface surfaces[G2_RAW_NAMING_SLOTS + 1u];
    uint32_t stamp;
    bool live; /* accepted in this raw mode */
    bool repeat; /* committed to run freely */
} RawSet;

/* Words 0 to 3 of slots 1 to 31 as the program wrote them since raw mode began. */
static RawSurface written[G2_RAW_NAMING_SLOTS + 1u];
/* sets[1] is the newest accepted list, sets[0] the one it replaced. */
static RawSet sets[2];

void g2_raw_named_reset(void)
{
    memset(written, 0, sizeof(written));
    memset(sets, 0, sizeof(sets));
}

void g2_raw_named_write(uint32_t slot, const uint32_t *words)
{
    RawSurface s = {words[0], words[1], words[2], words[3]};

    if (slot >= 1u && slot <= G2_RAW_NAMING_SLOTS) {
        written[slot] = s;
    }
}

void g2_raw_named_commit(uint32_t stamp, bool repeat)
{
    sets[0] = sets[1];
    memcpy(sets[1].surfaces, written, sizeof(written));
    sets[1].stamp = stamp;
    sets[1].live = true;
    sets[1].repeat = repeat;
}

/* The end of a surface's extent, BASE + (height - 1) x STRIDE + row bytes; 0 when it wraps. */
static uint32_t extent_end(const RawSurface *s)
{
    static const uint8_t bits[8] = {1, 0, 4, 8, 0, 0, 0, 0};
    uint32_t width = s->size & 0xffffu;
    uint32_t height = s->size >> 16;
    uint32_t row = (width * bits[s->word3 & 7u] + 7u) / 8u;
    uint32_t end = s->base + (height != 0 ? height - 1u : 0u) * s->stride + row;

    return end < s->base ? 0u : end;
}

static bool set_names(const RawSet *set, uint32_t vram, uint32_t bytes)
{
    for (uint32_t slot = 1; slot <= G2_RAW_NAMING_SLOTS; slot++) {
        const RawSurface *s = &set->surfaces[slot];
        if ((s->word3 & WORD3_VALID) == 0 || (s->word3 & WORD3_SPACE_ROLE) != 0) {
            continue;
        }
        uint32_t end = extent_end(s);
        if (s->base < vram + bytes && (end == 0 || end > vram)) {
            return true;
        }
    }
    return false;
}

/* The newest list counts while it runs freely or its frame is unpublished. The one it replaced
 * counts while its own frame is unpublished, or, if it ran freely, until the newest has started:
 * the start of the newest is the blank that published the old list's last frame. */
bool g2_raw_names(uint32_t vram, uint32_t bytes)
{
    const RawSet *newest = &sets[1];
    const RawSet *prior = &sets[0];
    bool newest_counts = newest->live && ((newest->repeat && g2_state.free_running) ||
                                          !gfx2_published(newest->stamp));
    bool prior_counts = prior->live && (!gfx2_published(prior->stamp) ||
                                        (prior->repeat && !gfx2_started(newest->stamp)));

    if (!g2_state.raw) {
        return false;
    }
    return (newest_counts && set_names(newest, vram, bytes)) ||
           (prior_counts && set_names(prior, vram, bytes));
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
