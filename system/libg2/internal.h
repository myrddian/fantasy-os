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
    uint32_t refusal; /* Cons32G2Frame's: the device's code and the refused command's node */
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
    bool measuring; /* inside g2_list_measure: text commands take no place */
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

/* part.c: the owner part of one device frame (spec/abi/libg2-v1.md#guarded-spans), built in RAM
 * (`g2_part`) and written by g2_part_commit. g2_part_open starts an empty part; g2_part_fits says
 * whether it can take `transfers` more transfers, `surfaces` more surface slots and `cost` more
 * edges (an upper bound, gfx2_charge's); g2_part_add appends one transfer that fits, whose
 * operands are slots; g2_part_surface gives the slot, 3 to 15, of a surface, or 0 when none is
 * left. g2_part_append is g2_part_add with the transfer's charge given; a transfer past
 * G2_PASS_TRANSFERS is not kept and makes the commit INVALID. g2_part_commit waits for nothing:
 * the caller has waited for the slot. It writes the part through the shadow (shadow.c), in
 * guarded spans, closes it with JUMP 512 and commits it with g2_commit. Once a span fails, or
 * while the scene is leased, nothing more is written and it returns that status (CONFLICT, LOST
 * or BUSY). g2_part_slot is the transfer slot of the part's n-th transfer. */
typedef struct {
    uint32_t base, size, stride, word3;
} G2SurfaceKey; /* a surface as the part tells surfaces apart */

/* The words of a transfer slot the library sets (Gfx2Transfer's, in descriptor order); words 10
 * to 15 are zero. A surface slot sets 4. */
#define G2_SLOT_USED 10u
#define G2_SURFACE_USED 4u

/* What a pass holds so far: transfers, surface slots and an upper bound of its edges. */
typedef struct {
    uint32_t count, surfaces, cost;
    G2SurfaceKey keys[GFX2_OWNER_SURFACES];
} G2PassHead;

/* A pass in RAM: each transfer's list word, and its slot words unless the shadow already holds
 * them (`same`), as the shadow of `generation` did when the transfer was stored. */
typedef struct {
    G2PassHead head;
    Cons32DeviceStatus status; /* OK, BUSY when refused, INVALID past G2_PASS_TRANSFERS */
    uint32_t generation;
    uint32_t slot[G2_PASS_TRANSFERS][G2_SLOT_USED];
    uint32_t list[G2_PASS_TRANSFERS];
    uint8_t same[G2_PASS_TRANSFERS];
    uint16_t node[G2_PASS_TRANSFERS]; /* the list node, from 0, each transfer came from */
} G2Part;

extern G2Part g2_part;

void g2_part_open(void);
bool g2_part_fits(uint32_t transfers, uint32_t surfaces, uint32_t cost);
void g2_part_add(const Gfx2Transfer *t);
void g2_part_append(const Gfx2Transfer *t, uint32_t charge);
uint32_t g2_part_surface(uint32_t base, uint32_t width, uint32_t height, uint32_t stride,
                         uint32_t word3);
Cons32DeviceStatus g2_part_commit(uint32_t flip, uint32_t *fence);
uint32_t g2_part_slot(uint32_t n);
/* Stores transfer `n` of the part, its operands already slots. */
void g2_part_put(G2Part *part, uint32_t n, const Gfx2Transfer *t);

/* shadow.c: the RAM shadow of the owner part (spec/abi/libg2-v1.md#incremental-writes, design
 * ruling V13). g2_shadow_write writes the words of `part` that differ from what the library last
 * wrote there, all of a slot or list word it does not know, each slot and each run of at most
 * G2_SPAN_WORDS list words in one guarded span opened only when a word of it changes, and adds
 * the words written to `*words`. A shadow word changes only once its span has written it.
 * g2_shadow_invalidate forgets every word and raises the generation, so the next write writes
 * all: every gfx2_set_init (g2_bind_frame), a failed span, a multi-pass submit, a submit failing
 * after a bank write and CONS32_G2_REBUILD call it, never between a part's open and its commit:
 * a part built against an older generation is INVALID. g2_shadow_holds is whether the shadow
 * holds transfer slot `n` as `t` would set it. */
#define G2_SPAN_WORDS 16u
Cons32DeviceStatus g2_shadow_write(const G2Part *part, uint32_t *words);
void g2_shadow_invalidate(void);
uint32_t g2_shadow_generation(void);
bool g2_shadow_holds(uint32_t n, const Gfx2Transfer *t);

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
/* The emit's helpers, shared with list_text.c. */
void g2_box_set(GfxBox *box, int32_t x, int32_t y, int32_t w, int32_t h);
void g2_box_clip(GfxBox *box, const GfxBox *by);
bool g2_box_empty(const GfxBox *box);
void g2_operand_fixed(G2Operand *operand, uint32_t slot);
void g2_operand_window(G2Operand *operand, const G2Clip *clip);
Gfx2Transfer *g2_emit_next(G2Emit *out, uint32_t op, uint32_t color, uint32_t mode);
void g2_emit_done(G2Emit *out);
Cons32DeviceStatus g2_emit(const Cons32G2Cmd *cmd, G2Clip *clip, G2Emit *out);

/* list_pass.c: passes (spec/abi/libg2-v1.md#passes). g2_pass_reset empties a pass head;
 * g2_pass_take adds the transfers of the command at list node `node` to the pass when they fit
 * its transfers, surfaces and cost, storing them in `store` unless it is NULL, and is false
 * otherwise. */
void g2_pass_reset(G2PassHead *head);
bool g2_pass_take(G2PassHead *head, G2Part *store, const G2Emit *emit, uint32_t node);

/* flavour/release.c or flavour/debug.c, whichever the build links
 * (spec/abi/libg2-v1.md#release-and-debug-builds): g2_debug is whether the build checks every
 * command; g2_cmd_check is the debug build's check of a command that is not hidden, INVALID for
 * one that breaks the list's rules. */
extern const bool g2_debug;
Cons32DeviceStatus g2_cmd_check(const Cons32G2Cmd *cmd);

/* list.c and list_pass.c: the walk of a draw list. It counts every node, hidden ones and CLIP
 * included, and a list of more than G2_WALK_LIMIT nodes, or a node that is not a whole
 * word-aligned command in RAM, is INVALID, so a cyclic list ends. g2_list_plan walks the list
 * once, emits every command, cuts it into passes and stores the first in `store` (NULL for a
 * measure): NO_SPACE past G2_PASS_LIMIT passes. A pass mark is where a pass starts: its first
 * node, the clip there, and the nodes, commands and transfers it takes. g2_list_pass emits pass
 * `p` (1 on) of the planned list again into g2_part, bounded by its mark, and is OK only when it
 * emitted exactly what the plan counted and ends where the next pass starts: a list changed
 * during the submit is INVALID and the pass must not be committed. */
#define G2_WALK_LIMIT 16384u
#define G2_PASS_LIMIT 8u

typedef struct {
    const Cons32G2Cmd *first;
    G2Clip clip;
    uint32_t index; /* the list node, from 0, of `first` */
    uint32_t nodes, commands, transfers;
} G2PassMark;

typedef struct {
    uint32_t passes, commands, transfers, cost;
    G2Part *store; /* the first pass's buffer, or NULL */
    G2PassHead *open; /* the pass being counted */
    G2PassHead head; /* passes after a stored first one */
    G2PassMark mark[G2_PASS_LIMIT];
} G2Plan;

Cons32DeviceStatus g2_list_plan(const Cons32G2List *list, G2Part *store, G2Plan *plan);
Cons32DeviceStatus g2_list_pass(const G2Plan *plan, uint32_t p);
/* list_pass.c: the plan's bookkeeping for the walk. g2_plan_begin starts pass 0 at the list's
 * first node; g2_plan_take places a command's transfers, starting a new pass at `cmd`, node
 * `index` of the list, when they do not fit; a command that does not fit an empty pass, or a
 * pass past G2_PASS_LIMIT, makes the plan's passes G2_PASS_LIMIT + 1 (NO_SPACE). g2_plan_end
 * closes the last pass of a list of `nodes` nodes. */
void g2_plan_begin(G2Plan *plan, const Cons32G2List *list, G2Part *store, const G2Clip *clip);
Cons32DeviceStatus g2_plan_take(G2Plan *plan, const Cons32G2Cmd *cmd, uint32_t index,
                                const G2Clip *clip, const G2Emit *emit);
void g2_plan_end(G2Plan *plan, uint32_t nodes);

/* font.c: the font cache of text commands. g2_font_rows is a glyph's 16 rows, read from Font
 * RAM at its first use since g2_font_reset (the open) or g2_font_reload. */
#define G2_GLYPH_ROWS 16u
void g2_font_reset(void);
const uint8_t *g2_font_rows(uint32_t glyph);

/* atlas.c, atlas_upload.c: the text atlas (spec/abi/libg2-v1.md#text-commands). A place is
 * `width` bytes from `offset` of line `line`, stale in copy c while bit c of `stale` is set.
 * g2_atlas_reset empties it (the open); g2_atlas_changed makes every place stale in both copies
 * (a font reload); g2_atlas_begin picks the copy a submit names; g2_atlas_place finds or takes a
 * command's place and compares its glyphs; g2_atlas_upload sends the current copy's stale
 * places, adding the bytes sent; g2_atlas_committed records which copy the committed set names.
 * g2_upload_chunk (asset_upload.c) sends one chunk in a guarded span, waiting where it can. */
#define G2_LINE_BYTES 128u
#define G2_LINE_PLACES 32u /* places of 4 bytes, the smallest */
#define G2_ATLAS_LINES 256u /* 16 rows a line: a copy is at most 4,096 rows */
#define G2_ATLAS_NONE 2u
#define G2_TEXT_CAPACITY 128u

typedef struct {
    uint16_t line;
    uint8_t offset, width, stale;
} G2Place;

typedef struct {
    uint32_t generation; /* raised by every g2_text_atlas, never 0 once one was taken */
    uint32_t font; /* raised by g2_atlas_changed; a command keeps the value it was compared at */
    uint32_t lines, asset[2], vram[2];
    uint8_t *glyphs; /* 128 bytes a line: the glyph each place's column holds */
    uint8_t *used; /* the bytes taken in each line */
    G2Place *places;
    uint32_t places_taken, stale[2];
    uint32_t current; /* the copy the submit being built names */
    uint32_t named; /* the copy the last committed set names, or G2_ATLAS_NONE */
    bool naming; /* the submit being built has a text command that draws */
} G2Atlas;

extern G2Atlas g2_atlas;

void g2_atlas_reset(void);
void g2_atlas_changed(void);
void g2_atlas_begin(void);
Cons32DeviceStatus g2_atlas_place(Cons32G2Cmd *cmd, uint32_t capacity, uint32_t count,
                                  const G2Place **out);
Cons32DeviceStatus g2_atlas_upload(uint32_t *bytes);
void g2_atlas_committed(void);
Cons32DeviceStatus g2_upload_chunk(uint32_t vram, const uint8_t *bytes, uint32_t count);

/* list_text.c: a TEXT command as its transfers, a FILL under it for opaque text in a logic mode
 * and an EXPAND from its place in the current atlas copy; NO_SPACE without an atlas or room,
 * INVALID when its glyphs are not bytes in RAM. */
Cons32DeviceStatus g2_text_emit(const Cons32G2Cmd *cmd, const G2Clip *clip, G2Emit *out);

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
