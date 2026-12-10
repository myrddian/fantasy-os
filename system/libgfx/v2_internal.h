/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_V2_INTERNAL_H
#define CONS32_LIBGFX_V2_INTERNAL_H

/* The V2 driver's core (spec/abi/libgfx-v3-frames.md), included by internal.h after its types:
 * the layout of the working set, the commit span and the fences. Only the v2_*.c files reach the
 * device, through <cons32_gfx2.h>. */

/* The list bank: a one-word gate before each part, and END in the last word. */
#define GFX2_OWNER_GATE 0u
#define GFX2_OWNER_FIRST 1u
#define GFX2_SCENE_GATE 512u
#define GFX2_SCENE_FIRST 513u
#define GFX2_LIST_END 1023u
#define GFX2_JUMP(target) (0x01000000u | (uint32_t)(target))
#define GFX2_FENCE 0x40000000u

/* The descriptor bank's slots. */
#define GFX2_SLOT_FRAME 0u
#define GFX2_SLOT_RASTER 1u
#define GFX2_SLOT_RASTER_FRONT 2u
#define GFX2_SLOT_OWNER_SURFACES 3u /* to 15 */
#define GFX2_SLOT_SCENE_SURFACES 16u /* to 31 */
#define GFX2_SLOT_SPRITES 32u /* to 159 */
#define GFX2_SLOT_PROGRAMS 160u /* to 164 */
#define GFX2_SLOT_UNIFORMS 165u
#define GFX2_SLOT_SCENE_TRANSFERS 166u /* to 191 */
#define GFX2_SLOT_OWNER_TRANSFERS 192u /* to 254 */
#define GFX2_SLOT_GATES 255u

/* The frame descriptor: two raster pages, two scene pages, SCENE_SIZE and the flags. */
#define GFX2_FRAME_SCENE_SIZE 4u
#define GFX2_FRAME_FLAGS 5u
#define GFX2_FRAME_RASTER_VALID 0x01u
#define GFX2_FRAME_SCENE_VALID 0x02u
#define GFX2_FRAME_FLIP_RASTER 0x10u
#define GFX2_FRAME_FLIP_SCENE 0x20u

/* The fixed VRAM map's display pages: the 1024 raster pair and the scene pair. */
#define GFX2_RASTER_1024_0 0x000000u
#define GFX2_RASTER_1024_1 0x0C0000u
#define GFX2_SCENE_0 0x180000u
#define GFX2_SCENE_1 0x1CB000u
#define GFX2_SCENE_SIZE_RESET 0x01E00280u

/* Sequence numbers wrap: a has reached b when (a - b) mod 2^32 is below 2^31. */
#define GFX2_REACHED(a, b) ((uint32_t)((a) - (b)) < 0x80000000u)

enum { GFX2_PART_OWNER, GFX2_PART_SCENE };

/* The session's side of the working set. Stamps and fences are COMMIT_SEQ values. */
typedef struct {
    uint32_t base; /* COMMIT_SEQ when the set was initialised: the session's oldest fence */
    uint32_t issued; /* the newest stamp one of the session's commits carries, */
    uint32_t prior; /* and the one before it */
    uint32_t started; /* the last fence seen started, */
    uint32_t published; /* and the last seen published */
    uint32_t commit_seq; /* COMMIT_SEQ after the session's last COMMIT */
    uint32_t seen_commit; /* the last FRAME_COMMIT value read, */
    uint32_t seen_frame; /* and FRAME_STARTED as read on seeing it change */
    uint32_t scene_size; /* SCENE_SIZE for the frame descriptor, written with a scene commit */
    uint32_t part; /* the part of a commit whose window has not been seen to end, */
    bool settling; /* while there is one */
    /* The last submitted scene, for gfx_frame_status. */
    uint32_t sprites_drawn, sprites_dropped, samples, streamed;
} Gfx2State;

extern Gfx2State gfx2_state;

/* v2_set.c: the layout. gfx2_set_init disarms both gates, writes the trailing JUMPs, END, the
 * frame descriptor and an empty gate record, and restarts the session's fences. gfx2_slot_write
 * stores 16 words with word 3 last. The gate calls are for a commit span: the caller holds
 * interrupts off. */
void gfx2_set_init(void);
void gfx2_slot_write(uint32_t slot, const uint32_t *words);
bool gfx2_gate_armed(uint32_t part, uint32_t *stamp);
void gfx2_gate_arm(uint32_t part, uint32_t stamp);
void gfx2_gate_disarm(uint32_t part);
void gfx2_gate_flip(uint32_t part);

/* v2_commit.c: gfx2_commit is the commit span, the wait for its copy window and the PENDING
 * span. It returns CONS32_DEVICE_BUSY, changing nothing, when a window is open and the caller
 * has interrupts off, and CONS32_DEVICE_IO for a refused list, with the part's gate disarmed.
 * gfx2_commit_start is the first span alone and gfx2_commit_settle the second, which returns
 * CONS32_DEVICE_PENDING while the window is open: the pair never sleeps. */
Cons32DeviceStatus gfx2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);
Cons32DeviceStatus gfx2_commit_start(uint32_t part, uint32_t flip, uint32_t *stamp);
Cons32DeviceStatus gfx2_commit_settle(void);
Cons32DeviceStatus gfx2_flush(uint32_t flags, uint32_t *fence);

/* v2_fence.c: whether the frame that runs a stamp has started or is published, the waits, and
 * the frame calls under the V2 driver. */
bool gfx2_started(uint32_t stamp);
bool gfx2_published(uint32_t stamp);
void gfx2_fences_note(void);
Cons32DeviceStatus gfx2_wait(uint32_t stamp, uint32_t event, uint32_t timeout_ms);
Cons32DeviceStatus gfx2_idle(void);
void gfx2_frame_status(Cons32GfxFrame *out);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
