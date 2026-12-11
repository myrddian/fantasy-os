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
#define G2_PRESENT_WORDS 5u
#define G2_GLYPH_WORDS 3u

/* The kernel's graphics epoch and ownership test (design ruling V6), found with SymLookup at
 * open. A kernel before plan Task 12 has neither (plan ruling N6). */
typedef uint32_t (*G2EpochFn)(void);
typedef int32_t (*G2OwnedFn)(void);
/* A probe build's hook on each guarded span's test (system/libg2/probe/hook.c); NULL in LIBG2. */
typedef Cons32DeviceStatus (*G2ProbeFn)(Cons32DeviceStatus status);
/* A probe build's call at the start of each slot wait, so a probe can act while g2_submit waits
 * between its measure and its emit; NULL in LIBG2. */
typedef void (*G2ProbeWaitFn)(void);

/* The last submit, as g2_frame_status reports it. bank_words counts the words its owner parts
 * wrote to the working banks: slots, list words and withdrawn surfaces. */
typedef struct {
    uint32_t passes, commands, transfers, cost, text_bytes, bank_words;
} G2Submit;

typedef struct {
    bool open; /* a session exists, from the claim to the close */
    bool opening; /* the open has not yet published its bind frame */
    bool claimed; /* the library took the graphics claim, which is the task's until it ends */
    int32_t owner; /* the task that opened */
    uint32_t mode; /* CONS32_G2_1024 or CONS32_G2_640 */
    uint32_t raster; /* RASTER and MODE as the session set them */
    uint32_t display_mode;
    uint32_t epoch; /* the graphics epoch the session holds the device in */
    bool raw; /* raw list mode (raw.c): the program owns the list bank and slots 1 to 254 */
    bool free_running; /* a raw list committed with REPEAT runs, with STOP and ONCE clear */
    /* MODE, RASTER and the five presentation registers as the open found them. */
    uint32_t saved[G2_DISPLAY_WORDS];
    G2EpochFn graphics_epoch;
    G2OwnedFn graphics_owned;
    G2ProbeFn probe;
    G2ProbeWaitFn probe_wait;
    G2Submit submit;
    bool submitting; /* inside g2_submit, whose parts add to `submit` */
    bool task_known; /* inside g2_submit after its first test: the caller is the owner */
    /* What the session last wrote to the presentation registers (control, origin, clip origin,
     * clip size, key) and the glyph registers (control, font, origin), for g2_restore (design
     * ruling V11). */
    uint32_t present[G2_PRESENT_WORDS];
    uint32_t glyph[G2_GLYPH_WORDS];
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
/* pointers.c: a word-aligned buffer of `length` bytes inside RAM, and a buffer of `length`
 * bytes inside RAM, which may be empty. */
bool g2_word_buffer(const void *pointer, uint32_t length);
bool g2_byte_buffer(const void *pointer, uint32_t length);

/* runs.c: copies between RAM and the device's block RAM, each run of at most 16 words or 64
 * bytes in a guarded span. They stop at the first span that fails and return its status. */
Cons32DeviceStatus g2_copy_words(volatile uint32_t *to, const volatile uint32_t *from,
                                 uint32_t count);
Cons32DeviceStatus g2_copy_bytes(volatile uint8_t *to, const volatile uint8_t *from,
                                 uint32_t count);

/* display.c: the region table as LIBGFX v1's open and close leave it, four regions (16 words)
 * a call, groups 0 to 3; the caller holds a guarded span. */
#define G2_REGION_GROUPS 4u
void g2_regions_reset(uint32_t group);

/* commit.c. g2_commit is gfx2_commit_start in a guarded span, a yield or a poll through the copy
 * window, and gfx2_commit_settle in a guarded span: it never returns with the PENDING span
 * open. g2_bind_frame writes the working set of an empty frame that names the session's raster
 * pair and the scene pair; the caller holds a guarded span. g2_wait_published waits, at most
 * G2_SETTLE_FRAMES blanks, for a stamp's publication while the session keeps the device. */
Cons32DeviceStatus g2_commit(uint32_t part, uint32_t flip, uint32_t *stamp);
void g2_bind_frame(void);
Cons32DeviceStatus g2_wait_published(uint32_t stamp);

/* frame.c. g2_slot_wait waits until the session's last commit has started, which frees the
 * working set and the pending slot; where it cannot sleep (`sleeps` false or interrupts off) it
 * returns BUSY instead. It returns CONFLICT or LOST once the device is not the session's, and
 * CONFLICT for a commit that was discarded or that has not started after G2_SETTLE_FRAMES
 * blanks. */
Cons32DeviceStatus g2_slot_wait(bool sleeps);

/* part.c: the owner part of one device frame (spec/abi/libg2-v1.md#guarded-spans). The caller
 * has waited for the slot. g2_part_open starts an empty part; g2_part_fits says whether it can
 * take `transfers` more transfers, `surfaces` more surface slots and `cost` more edges (an upper
 * bound, gfx2_charge's); g2_part_add appends one transfer that fits; g2_part_surface gives the
 * slot, 3 to 15, of a surface, or 0 when none is left or the part has failed. Every slot and
 * every run of at most 16 list words is written in a guarded span. Once a span fails, or while
 * the scene is leased, the part writes nothing more and g2_part_commit returns that status
 * (CONFLICT, LOST or BUSY); otherwise it closes the part with JUMP 512 and commits it with
 * g2_commit. g2_part_append is g2_part_add with the transfer's charge given. A transfer past the
 * part's G2_PASS_TRANSFERS is not written and makes the commit INVALID. */
typedef struct {
    uint32_t base, size, stride, word3;
} G2SurfaceKey; /* a surface as the part and the list's measure tell surfaces apart */

void g2_part_open(void);
bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost);
void g2_part_add(const Gfx2Transfer *t);
void g2_part_append(const Gfx2Transfer *t, uint32_t charge);
uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride,
                         uint32_t word3);
Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence);

/* What every frame costs before its transfers, as the frame builder bounds it (FRAME_FIXED in
 * system/libgfx/v2_batch.c). */
#define G2_FRAME_FIXED (64u + 4096u + 8u)

/* list_emit.c: a draw command as its transfers (spec/abi/libg2-v1.md#the-draw-list). An operand
 * is a fixed slot (`slot` not 0: 1 the raster back page, 2 its front page), a surface that the
 * part gives a slot (`word3` not 0) or none (all zero); a fixed source also gives its size.
 * g2_emit_begin sets the clip to the whole raster, as a list starts. g2_emit gives a command's
 * transfers, none for a hidden command, a CLIP or one the clip removes; INVALID for a command
 * that breaks the list's rules and NO_SPACE for TEXT. It reads no device word. */
#define G2_CMD_TRANSFERS 2u

typedef struct {
    uint32_t slot, base, width, height, stride, word3;
} G2Operand;

/* `charge` is gfx2_charge of each transfer, computed once. */
typedef struct {
    Gfx2Transfer transfer[G2_CMD_TRANSFERS];
    G2Operand source[G2_CMD_TRANSFERS], destination[G2_CMD_TRANSFERS];
    uint32_t charge[G2_CMD_TRANSFERS];
    uint32_t count;
} G2Emit;

typedef struct {
    GfxBox page, clip;
} G2Clip;

void g2_emit_begin(G2Clip *clip);
Cons32DeviceStatus g2_emit(const Cons32G2Cmd *cmd, G2Clip *clip, G2Emit *out);

/* list.c: the walk of a draw list. It counts every node, hidden ones and CLIP included, and a
 * list of more than G2_WALK_LIMIT nodes, or a node that is not a whole word-aligned command in
 * RAM, is INVALID, so a cyclic list ends. g2_list_fit measures what a list takes and gives OK when it
 * fits one pass, NO_SPACE when it does not; g2_list_emit appends its transfers to the open part.
 * The emit's walk is bounded too, and it returns OK only when it appended exactly what `fit`
 * counted: a list changed during the submit is INVALID and its part must not be committed. */
#define G2_WALK_LIMIT 16384u

typedef struct {
    uint32_t commands, transfers, surfaces, cost;
} G2Fit;

Cons32DeviceStatus g2_list_fit(const Cons32G2List *list, G2Fit *out);
Cons32DeviceStatus g2_list_emit(const Cons32G2List *list, const G2Fit *fit);

/* asset.c: the asset heap (spec/abi/libg2-v1.md#assets, Stage 7 ruling L17), first fit over
 * G2_ASSET_BASE to VRAM_SIZE - 1 with G2_ASSET_LIMIT handles. A handle is a generation above
 * the slot in its low five bits, so a freed handle is never live again. `taken` is the extent
 * the asset holds, whole pages for CONS32_G2_ASSET_PAGE; `bytes` is what it was asked for,
 * rounded up to a word. g2_asset_entry is the live asset of a handle, or NULL. g2_asset_take
 * allocates without a session test and gives the handle, or 0 when the heap or the handles are
 * full (the text atlas uses it). g2_assets_reset empties the heap; g2_assets_free is its free
 * bytes. g2_asset_resolve describes a live asset as g2_asset_info does. g2_assets_lose marks
 * every asset lost (design ruling V12). */
#define G2_ASSET_LIMIT 32u

typedef struct {
    uint32_t handle; /* 0 for a free slot */
    uint32_t vram, bytes, taken;
    uint32_t width, height, stride, format; /* the surface, all 0 until g2_asset_surface */
    bool lost;
} G2Asset;

G2Asset *g2_asset_entry(uint32_t asset);
uint32_t g2_asset_take(uint32_t bytes, uint32_t flags);
void g2_assets_reset(void);
uint32_t g2_assets_free(void);
bool g2_asset_resolve(uint32_t asset, Cons32G2Asset *out);
void g2_assets_lose(void);
/* Every frame surface that names an asset records the asset's START address: gfx2_flight_names,
 * which g2_asset_free asks, compares starts only. Later commands (the draw list, the atlas) must
 * keep it so; a surface at an offset inside an asset would not hold the free. */

/* raw_named.c: whether a raw list that may still touch memory names VRAM in [vram, vram + bytes):
 * a VRAM surface without a display role in slots 1 to 31 (the slots a set's upload locks take,
 * upload ruling U2) whose extent overlaps it. The newest accepted list counts while it runs
 * freely or its frame is unpublished, the one it replaced while its frame is unpublished or, if it
 * ran freely, until the newest has started. g2_raw_named_reset forgets both and what the program
 * wrote; g2_raw_named_write records a slot the program wrote; g2_raw_named_commit makes what was
 * written the newest set. */
#define G2_RAW_NAMING_SLOTS 31u
bool g2_raw_names(uint32_t vram, uint32_t bytes);
void g2_raw_named_reset(void);
void g2_raw_named_write(uint32_t slot, const uint32_t *words);
void g2_raw_named_commit(uint32_t stamp, bool repeat);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
