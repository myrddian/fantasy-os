/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBG2_INTERNAL_H
#define CONS32_LIBG2_INTERNAL_H

/* LIBG2 links six of LIBGFX's V2 driver objects (spec/abi/libg2-v1.md#names-and-build), so it
 * sees their names, the gfx2_* layer, through LIBGFX's own internal header. Nothing of LIBGFX
 * is compiled again: host.c defines the names those objects take from the rest of LIBGFX. */
#include "../libgfx/internal.h"

#include <cons32_g2.h>
#include <cons32_gfx2.h>

#define G2_PASS_TRANSFERS 223u
#define G2_ASSET_BASE 0x800000u /* the asset heap runs to VRAM_SIZE - 1 */
#define G2_SETTLE_FRAMES 64u /* the most vertical blanks a wait for one frame takes */
#define G2_DISPLAY_WORDS 7u
#define G2_SYSTEM_V2 0x8u /* SYSTEM_FEATURES bit 3: the machine has the V2 device */

/* The kernel's graphics epoch and ownership test (design ruling V6), found with SymLookup at
 * open. A kernel before plan Task 12 has neither (plan ruling N6). */
typedef uint32_t (*G2EpochFn)(void);
typedef int32_t (*G2OwnedFn)(void);

typedef struct {
    bool open; /* a session exists, from the claim to the close */
    bool opening; /* the open has not yet published its bind frame */
    bool claimed; /* the library took the graphics claim, which is the task's until it ends */
    int32_t owner; /* the task that opened */
    uint32_t mode; /* CONS32_G2_1024 or CONS32_G2_640 */
    uint32_t raster; /* RASTER and MODE as the session set them */
    uint32_t display_mode;
    uint32_t epoch; /* the graphics epoch the session holds the device in */
    /* MODE, RASTER and the five presentation registers as the open found them. */
    uint32_t saved[G2_DISPLAY_WORDS];
    G2EpochFn graphics_epoch;
    G2OwnedFn graphics_owned;
} G2State;

extern G2State g2_state;

/* guard.c (design ruling V16). g2_access is the test of every call that reaches the device:
 * INVALID without a session of the caller's, CONFLICT while another task has the screen, LOST
 * once the epoch has changed, else OK. g2_owned is the first two alone, for the close. Both may
 * be called with interrupts off. A guarded span is g2_guard_begin, the writes when its status is
 * OK, and g2_guard_end. g2_epoch_now is the kernel's epoch, 0 before plan Task 12. */
Cons32DeviceStatus g2_access(void);
Cons32DeviceStatus g2_owned(void);
uint32_t g2_guard_begin(Cons32DeviceStatus *status);
uint32_t g2_guard_owned(Cons32DeviceStatus *status);
void g2_guard_end(uint32_t enabled);
uint32_t g2_epoch_now(void);
/* pointers.c: a word-aligned buffer of `length` bytes inside RAM. */
bool g2_word_buffer(const void *pointer, uint32_t length);

/* commit.c. g2_commit is gfx2_commit_start in a guarded span, a yield or a poll through the copy
 * window, and gfx2_commit_settle in a guarded span: it never returns with the PENDING span
 * open. g2_bind_frame writes the working set of an empty frame that names the session's raster
 * pair and the scene pair; the caller holds a guarded span. g2_wait_published waits, at most
 * G2_SETTLE_FRAMES blanks, for a stamp's publication while the session keeps the device. */
Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);
void g2_bind_frame(void);
Cons32DeviceStatus g2_wait_published(uint32_t stamp);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
