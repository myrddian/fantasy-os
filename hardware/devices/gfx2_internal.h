/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_GFX2_INTERNAL_H
#define CONS32_GFX2_INTERNAL_H

#include "graphics_layout.h"
#include "video_list_tick.h"

/* The Graphics V2 words of payload v11 (snapshot format v19). Each register word holds the value
 * a read of that register would return. Words without a name are reserved and zero. */
enum gfx2_word {
    GFX2_CONTROL = 0,
    GFX2_FRAME_STATE,
    GFX2_COMMIT_STATE,
    GFX2_DEFERRED,
    GFX2_RASTER_FRONT,
    GFX2_SCENE_FRONT,
    GFX2_COMMIT_SEQ,
    GFX2_COMMIT_RESULT,
    GFX2_COMMIT_COST,
    GFX2_FRAME_COMMIT,
    GFX2_FRAME_STARTED,
    GFX2_FRAME_PUBLISHED,
    GFX2_FRAME_COST,
    GFX2_FRAME_REMAINING,
    GFX2_COMMIT_REFUSALS,
    GFX2_UPLOAD_REFUSALS,
    GFX2_COPY_WINDOW,
    GFX2_RELEASE_IN_WINDOW,
    GFX2_LONG_ACCESS,
    GFX2_RASTER_PAGE0 = 20,
    GFX2_RASTER_PAGE1,
    GFX2_SCENE_PAGE0,
    GFX2_SCENE_PAGE1,
    GFX2_SCENE_SIZE,
    GFX2_UPLOAD_DEST = 32,
    GFX2_UPLOAD_LENGTH,
    GFX2_UPLOAD_STATE,
    GFX2_UPLOAD_RESULT,
    GFX2_UPLOAD_REMAINING,
    GFX2_UPLOAD_LEVEL,
    GFX2_UPLOAD_RANGE_START,
    GFX2_UPLOAD_RANGE_LENGTH,
    GFX2_UPLOAD_DRAINED,
    GFX2_UPLOAD_NEXT_DRAIN,
    GFX2_UPLOAD_FIFO = 48,
};

enum gfx2_upload_state { GFX2_UPLOAD_IDLE, GFX2_UPLOAD_OPEN, GFX2_UPLOAD_DRAINING };
enum gfx2_frame_state { GFX2_FRAME_IDLE, GFX2_FRAME_RUNNING, GFX2_FRAME_COMPLETE };
enum gfx2_commit_state { GFX2_COMMIT_NONE, GFX2_COMMIT_VALIDATING, GFX2_COMMIT_PENDING,
                         GFX2_COMMIT_REFUSED };

#define GFX2_CONTROL_STOP UINT32_C(1)
#define GFX2_CONTROL_ONCE UINT32_C(2)
#define GFX2_BANK_COPY_EDGES UINT32_C(5120)

/* Command-list ISA v1: the list bank, the descriptor slots, the bounds and the frame cost. */
#define GFX2_LIST_WORDS UINT32_C(1024)
#define GFX2_SLOT_WORDS UINT32_C(16)
#define GFX2_FREE_SLOT UINT32_C(32)
#define GFX2_COMMAND_CAP UINT32_C(4096)
#define GFX2_CALL_DEPTH 4
#define GFX2_LOOP_DEPTH 2
#define GFX2_FRAME_BASE UINT32_C(64)
#define GFX2_L_FRAME UINT32_C(4096)
#define GFX2_R_MIN UINT32_C(8)
#define GFX2_FRAME_COST_MAX UINT32_C(16000000)

/* Validation codes, reported in COMMIT_RESULT bits 7:0 with the word index in bits 25:16. */
enum gfx2_code {
    GFX2_VALID,
    GFX2_ENCODING,
    GFX2_TARGET,
    GFX2_NESTING,
    GFX2_CAP,
    GFX2_DESCRIPTOR,
    GFX2_BOUNDS,
    GFX2_TRANSFER,
    GFX2_COST,
    GFX2_STATE
};

/* Frame descriptor flags, word 5 of slot 0. */
#define GFX2_RASTER_VALID UINT32_C(0x01)
#define GFX2_SCENE_VALID UINT32_C(0x02)
#define GFX2_RASTER_FLIP UINT32_C(0x10)
#define GFX2_SCENE_FLIP UINT32_C(0x20)

/* The upload window (spec/devices/mmio-v14-upload.md). */
#define GFX2_UPLOAD_DRAIN_EDGES UINT32_C(2)
#define GFX2_UPLOAD_FIFO_WORDS UINT32_C(16)
#define GFX2_UPLOAD_PAGE_BYTES UINT32_C(65536)

/* Display pages (command-list ISA v1, frame descriptor). */
#define GFX2_RASTER_PAGE_BYTES UINT32_C(786432)
#define GFX2_SCENE_PAGE_BYTES UINT32_C(307200)
#define GFX2_SCENE_SIZE_RESET ((UINT32_C(480) << 16) | UINT32_C(640))

/* The register page F005C300-F005C3FF, as offsets from the video base F005C000. */
#define GFX2_PAGE_BASE UINT32_C(0x300)
#define GFX2_PAGE_END UINT32_C(0x400)

/* The bank sets are stored by role (format v19 ruling S8): working, pending, active. Each set is
 * its 4,096-byte list bank followed by its 16,384-byte descriptor bank. */
enum gfx2_role { GFX2_WORKING, GFX2_PENDING, GFX2_ACTIVE };

/* The space codes of cons32_gfx_read (ABI v22, Inspection). Codes 0-4 are the surface space
 * codes; each bank set has its list bank at an even code and its descriptor bank after it. The
 * frame timeline names a set by its list-bank code. */
enum gfx2_read_space {
    GFX2_READ_VRAM,
    GFX2_READ_TRAM_INPUT,
    GFX2_READ_TRAM_MAP,
    GFX2_READ_OUTPUT_0,
    GFX2_READ_OUTPUT_1,
    GFX2_READ_WORKING_LIST = 8,
    GFX2_READ_WORKING_DESCRIPTORS,
    GFX2_READ_PENDING_LIST,
    GFX2_READ_PENDING_DESCRIPTORS,
    GFX2_READ_ACTIVE_LIST,
    GFX2_READ_ACTIVE_DESCRIPTORS
};

static inline uint32_t gfx2_word(const uint8_t *state, uint32_t word)
{
    return le_read(state + CONS32_V2_GFX_WORDS_OFFSET + 4 * word);
}

static inline void gfx2_word_write(uint8_t *state, uint32_t word, uint32_t value)
{
    le_write(state + CONS32_V2_GFX_WORDS_OFFSET + 4 * word, value);
}

static inline uint8_t *gfx2_set(uint8_t *state, enum gfx2_role role)
{
    return state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES * (uint32_t)role;
}

static inline const uint8_t *gfx2_set_const(const uint8_t *state, enum gfx2_role role)
{
    return state + CONS32_V2_BANK_SETS_OFFSET + CONS32_V2_SET_BYTES * (uint32_t)role;
}

/* A SCENE_SIZE word: width 1-640 in bits 9:0, height 1-480 in bits 24:16, other bits zero. */
static inline bool gfx2_scene_size_valid(uint32_t size)
{
    uint32_t width = size & 0x3ffu;
    uint32_t height = (size >> 16) & 0x1ffu;
    return (size & ~UINT32_C(0x01ff03ff)) == 0 && width >= 1 && width <= CONS32_SCREEN_WIDTH &&
           height >= 1 && height <= CONS32_SCREEN_HEIGHT;
}

/* A word of a set's list bank, or of one of its descriptor slots. */
static inline uint32_t gfx2_list_word(const uint8_t *set, uint32_t index)
{
    return le_read(set + 4 * index);
}

static inline uint32_t gfx2_slot_word(const uint8_t *set, uint32_t slot, uint32_t word)
{
    return le_read(set + CONS32_V2_LIST_BYTES + 4 * (GFX2_SLOT_WORDS * slot + word));
}

/* Reset (gfx2_reset.c). */
void gfx2_reset(uint8_t *state);

/* The payload v11 rules of snapshot format v19, Restore, "A V2 file" (gfx2_valid.c). gfx2_valid
 * is all of them but the cross-checks with the CPU block; the next three are its named steps.
 * gfx2_frame_valid covers Frame and Sets, gfx2_commit_valid Commit, gfx2_retired_zero the zero
 * words. gfx2_between_edges_valid adds the rules a state inside an edge may break. */
bool gfx2_valid(const uint8_t *state);
bool gfx2_frame_valid(const uint8_t *state);
bool gfx2_commit_valid(const uint8_t *state);
bool gfx2_retired_zero(const uint8_t *state);
bool gfx2_between_edges_valid(const uint8_t *state);

/* The register page and the kept V1 registers (gfx2_registers.c). */
uint64_t gfx2_register_access(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                              uint32_t lanes);
bool gfx2_v1_register_kept(uint32_t offset);
uint64_t gfx2_graphics_release(uint8_t *state, uint32_t value);
bool gfx2_register_peek(const uint8_t *state, uint32_t offset, uint32_t *value);

/* The V2 half of cons32_video_peek (gfx2_inspect.c): the register page and the kept V1 offsets. */
bool gfx2_peek(const uint8_t *state, uint32_t offset, uint32_t *value);

/* The upload registers 340-354, OPEN and ABORT (gfx2_upload.c). */
uint64_t gfx2_upload_register(uint8_t *state, uint32_t offset, bool write, uint32_t data,
                              uint32_t lanes);
uint32_t gfx2_upload_read(const uint8_t *state, uint32_t offset);
void gfx2_upload_abort(uint8_t *state);
bool gfx2_upload_unfinished(const uint8_t *state);

/* An unfinished upload whose recorded range touches the reference mask of the set. */
bool gfx2_upload_blocks(const uint8_t *state, const uint8_t *set);

/* The "Upload" and "Locks" rules of snapshot format v19, Restore. */
bool gfx2_upload_valid(const uint8_t *state);

/* The push, the FIFO and the drain step (gfx2_upload_fifo.c). gfx2_upload_push serves a write or
 * read of the upload window F0270000-F027FFFF; gfx2_upload_drain is per-edge step 1. */
uint64_t gfx2_upload_push(uint8_t *state, bool write, uint32_t data, uint32_t lanes,
                          uint32_t waited);
void gfx2_upload_drain(uint8_t *state);

/* COMMIT, the copy window and its result (gfx2_commit.c). */
uint64_t gfx2_commit_write(uint8_t *state, uint32_t value);
bool gfx2_copy_window_open(const uint8_t *state);
void gfx2_commit_tick(uint8_t *state);
void gfx2_commit_release(uint8_t *state);

/* The validation pre-pass (gfx2_validate.c). Returns the code; on a refusal *index is the word
 * index of the offending command, and when valid *cost is the frame cost C. Pure in the set and
 * the machine parameters. gfx2_execute runs a frame of a set with its effects and returns its
 * C, or 0, changing nothing, when the set does not validate. */
uint32_t gfx2_validate(const uint8_t *set, const uint8_t *state, uint32_t *cost, uint32_t *index);
uint32_t gfx2_execute(uint8_t *state, const uint8_t *set);

/* The graphics block-RAM window of bus memory v9 (gfx2_window.c). */
uint64_t gfx2_window_access(uint8_t *state, uint32_t command, uint32_t address, uint32_t data,
                            uint32_t lanes, uint32_t waited);
/* Whether word 18 agrees with the CPU's latched request (command, address, wait count), which
 * the caller has established is the CPU's and not a list channel's (format v19, Restore). */
bool gfx2_long_access_valid(const uint8_t *state, uint32_t command, uint32_t address,
                            uint32_t waited);

/* The reference mask of a set as byte extents, and the lock test (gfx2_mask.c). An extent is a
 * VRAM byte range; two ranges touch when their 64 KiB page intervals intersect. A set's extents
 * are the pages of its valid pairs, then its roleless VRAM surfaces. gfx2_set_extents fills at
 * most GFX2_EXTENT_MAX extents and returns the count. gfx2_live_touches tests the pending set
 * while the commit state is PENDING and the active set while the machine is not stopped. */
typedef struct {
    uint32_t first, bytes;
} Gfx2Extent;

#define GFX2_EXTENT_MAX 35
uint32_t gfx2_set_extents(const uint8_t *state, const uint8_t *set, Gfx2Extent *extents);
bool gfx2_set_touches(const uint8_t *state, const uint8_t *set, uint32_t first, uint32_t bytes);
bool gfx2_live_touches(const uint8_t *state, uint32_t first, uint32_t bytes);

/* The video tick of a V2 machine (gfx2_frame.c). */
VideoListOwner gfx2_tick(uint8_t *state, bool list_enabled);

/* The scheduled events of the quiet-edge skip (gfx2_quiet.c). gfx2_next_event is the smallest
 * nonzero distance of the upload drain, the copy window and the RUNNING frame, or 0 when none
 * is counting. gfx2_advance_quiet subtracts quiet edges, fewer than that distance, from each. */
uint32_t gfx2_next_event(const uint8_t *state);
void gfx2_advance_quiet(uint8_t *state, uint32_t edges);

/* Composition sources in VRAM (gfx2_compose.c). NULL when a binding would run past VRAM. */
const uint8_t *gfx2_front_raster(const uint8_t *state);
const uint8_t *gfx2_front_scene(const uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
