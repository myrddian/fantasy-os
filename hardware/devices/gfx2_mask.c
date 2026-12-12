/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_cp.h"

/* A set's reference mask as byte extents (ruling P7), tested by page interval. */

/* The extents of valid surface descriptors in slots 1 to 31 whose space is VRAM and that have
 * no display role. A role's page is already covered by its pair. */
static uint32_t surface_extents(const uint8_t *state, const uint8_t *set, Gfx2Extent *extents)
{
    uint32_t count = 0;
    for (uint32_t slot = 1; slot < GFX2_FREE_SLOT; slot++) {
        if (gfx2_surface_extent(state, set, slot, &extents[count])) {
            count++;
        }
    }
    return count;
}

/* The two pages of each valid display pair of slot 0. An invalid pair contributes nothing. */
static uint32_t frame_extents(const uint8_t *set, Gfx2Extent *extents)
{
    uint32_t flags = gfx2_slot_word(set, 0, 5);
    uint32_t count = 0;
    for (uint32_t pair = 0; pair < 2; pair++) {
        if (!(flags & (GFX2_RASTER_VALID << pair))) {
            continue;
        }
        uint32_t bytes = pair == 0 ? GFX2_RASTER_PAGE_BYTES : GFX2_SCENE_PAGE_BYTES;
        for (uint32_t page = 0; page < 2; page++) {
            extents[count].first = gfx2_slot_word(set, 0, 2 * pair + page);
            extents[count].bytes = bytes;
            count++;
        }
    }
    return count;
}

uint32_t gfx2_set_extents(const uint8_t *state, const uint8_t *set, Gfx2Extent *extents)
{
    uint32_t count = frame_extents(set, extents);
    return count + surface_extents(state, set, extents + count);
}

static bool extents_touch(Gfx2Extent extent, uint32_t first, uint32_t bytes)
{
    if (extent.bytes == 0 || bytes == 0) {
        return false;
    }
    uint64_t extent_last = ((uint64_t)extent.first + extent.bytes - 1) / GFX2_UPLOAD_PAGE_BYTES;
    uint64_t range_last = ((uint64_t)first + bytes - 1) / GFX2_UPLOAD_PAGE_BYTES;
    return extent.first / GFX2_UPLOAD_PAGE_BYTES <= range_last &&
           first / GFX2_UPLOAD_PAGE_BYTES <= extent_last;
}

bool gfx2_set_touches(const uint8_t *state, const uint8_t *set, uint32_t first, uint32_t bytes)
{
    Gfx2Extent extents[GFX2_EXTENT_MAX];
    uint32_t count = gfx2_set_extents(state, set, extents);
    for (uint32_t index = 0; index < count; index++) {
        if (extents_touch(extents[index], first, bytes)) {
            return true;
        }
    }
    return false;
}

/* The machine is stopped when STOP is set and no frame is in flight. */
static bool machine_stopped(const uint8_t *state)
{
    return (gfx2_word(state, GFX2_CONTROL) & GFX2_CONTROL_STOP) &&
           gfx2_word(state, GFX2_FRAME_STATE) == GFX2_FRAME_IDLE;
}

bool gfx2_live_touches(const uint8_t *state, uint32_t first, uint32_t bytes)
{
    if (gfx2_word(state, GFX2_COMMIT_STATE) == GFX2_COMMIT_PENDING &&
        gfx2_set_touches(state, gfx2_set_const(state, GFX2_PENDING), first, bytes)) {
        return true;
    }
    return !machine_stopped(state) &&
           gfx2_set_touches(state, gfx2_set_const(state, GFX2_ACTIVE), first, bytes);
}
