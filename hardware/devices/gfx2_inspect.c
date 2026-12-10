/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_internal.h"

#include "video_internal.h"

#include <string.h>

/* Host inspection of a Graphics V2 array (ABI v22, Inspection). Everything here reads and
 * nothing writes, so a debugger can run between any two edges without altering a replay. */

enum gfx2_space {
    SPACE_VRAM,
    SPACE_TRAM_INPUT,
    SPACE_TRAM_MAP,
    SPACE_OUTPUT_0,
    SPACE_OUTPUT_1,
    SPACE_WORKING_LIST = 8,
    SPACE_WORKING_DESCRIPTORS,
    SPACE_PENDING_LIST,
    SPACE_PENDING_DESCRIPTORS,
    SPACE_ACTIVE_LIST,
    SPACE_ACTIVE_DESCRIPTORS,
};

#define DESCRIPTOR_BYTES UINT32_C(16384)

typedef struct {
    const uint8_t *bytes;
    uint32_t size;
} Space;

static Space bank_space(const uint8_t *state, enum gfx2_role role, bool descriptors)
{
    const uint8_t *set = gfx2_set_const(state, role);
    if (role == GFX2_PENDING && gfx2_word(state, GFX2_COMMIT_STATE) != GFX2_COMMIT_VALIDATING &&
        gfx2_word(state, GFX2_COMMIT_STATE) != GFX2_COMMIT_PENDING) {
        return (Space){NULL, descriptors ? DESCRIPTOR_BYTES : CONS32_V2_LIST_BYTES};
    }
    return descriptors ? (Space){set + CONS32_V2_LIST_BYTES, DESCRIPTOR_BYTES}
                       : (Space){set, CONS32_V2_LIST_BYTES};
}

/* bytes is NULL for a space that reads as zero; size is 0 for an unknown space. */
static Space find_space(const uint8_t *state, uint32_t space)
{
    switch (space) {
    case SPACE_VRAM:
        return (Space){state + gfx2_offset_vram(state), reg_read(state, VRAM_BYTES)};
    case SPACE_TRAM_INPUT:
        return (Space){state + gfx2_offset_tram_input(state), reg_read(state, TRAM_INPUT_BYTES)};
    case SPACE_TRAM_MAP:
        return (Space){state + gfx2_offset_tram_map(state), reg_read(state, TRAM_MAP_BYTES)};
    case SPACE_OUTPUT_0:
    case SPACE_OUTPUT_1:
        return (Space){state + gfx2_offset_tram_output(state, space - SPACE_OUTPUT_0),
                       reg_read(state, TRAM_OUTPUT_BYTES)};
    case SPACE_WORKING_LIST:
    case SPACE_WORKING_DESCRIPTORS:
        return bank_space(state, GFX2_WORKING, space == SPACE_WORKING_DESCRIPTORS);
    case SPACE_PENDING_LIST:
    case SPACE_PENDING_DESCRIPTORS:
        return bank_space(state, GFX2_PENDING, space == SPACE_PENDING_DESCRIPTORS);
    case SPACE_ACTIVE_LIST:
    case SPACE_ACTIVE_DESCRIPTORS:
        return bank_space(state, GFX2_ACTIVE, space == SPACE_ACTIVE_DESCRIPTORS);
    default:
        return (Space){NULL, 0};
    }
}

uint32_t cons32_gfx_read(const uint8_t *state, uint32_t space, uint32_t address, uint8_t *bytes,
                         uint32_t count)
{
    if (!graphics_is_v2(state) || count == 0) {
        return 0;
    }
    Space memory = find_space(state, space);
    if ((uint64_t)address + count > memory.size) {
        return 0;
    }
    if (memory.bytes == NULL) {
        memset(bytes, 0, count);
    } else {
        memcpy(bytes, memory.bytes + address, count);
    }
    return count;
}

uint32_t cons32_gfx_frame(const uint8_t *state, uint32_t *words)
{
    if (!graphics_is_v2(state)) {
        return 0;
    }
    uint32_t raster = gfx2_word(state, GFX2_RASTER_FRONT) & 1u;
    uint32_t scene = gfx2_word(state, GFX2_SCENE_FRONT) & 1u;
    static const uint32_t source[] = {GFX2_FRAME_STATE,   GFX2_COMMIT_STATE, GFX2_CONTROL,
                                      GFX2_DEFERRED,      GFX2_RASTER_FRONT, GFX2_SCENE_FRONT};
    for (uint32_t i = 0; i < 6; i++) {
        words[i] = gfx2_word(state, source[i]);
    }
    words[6] = gfx2_word(state, GFX2_RASTER_PAGE0 + raster);
    words[7] = gfx2_word(state, GFX2_SCENE_PAGE0 + scene);
    static const uint32_t tail[] = {GFX2_SCENE_SIZE,    GFX2_FRAME_COST,   GFX2_FRAME_REMAINING,
                                    GFX2_COPY_WINDOW,   GFX2_UPLOAD_STATE, GFX2_UPLOAD_LEVEL,
                                    GFX2_UPLOAD_NEXT_DRAIN};
    for (uint32_t i = 0; i < 7; i++) {
        words[8 + i] = gfx2_word(state, tail[i]);
    }
    words[15] = 0;
    return 1;
}

bool gfx2_peek(const uint8_t *state, uint32_t offset, uint32_t *value)
{
    if (offset >= GFX2_PAGE_BASE) {
        return offset < GFX2_PAGE_END && gfx2_register_peek(state, offset, value);
    }
    return gfx2_v1_register_kept(offset) && video_peek_v1(state, offset, value);
}
