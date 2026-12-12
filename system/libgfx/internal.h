/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_INTERNAL_H
#define CONS32_LIBGFX_INTERNAL_H

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>
#include <stdbool.h>
#include <stddef.h>

#define GFX_BATCH 32u
#define GFX_BLIT_FILL_THRESHOLD 128u
#define GFX_BITMAP_LIMIT 32u
#define GFX_GLYPH_WIDTH 8u
#define GFX_GLYPH_HEIGHT 16u
#define GFX_GLYPH_LIMIT 128u /* glyphs in one text call */
/* Raster text's part of scratch: the 1-bit font rows it expands from, 16 bytes a glyph, then the
 * descriptor queue that draws a whole string, a glyph's entries and the background's bands. */
#define GFX_FONT_BYTES 4096u
#define GFX_TEXT_QUEUE_BYTES 8192u
#define GFX_TEXT_AREA (GFX_FONT_BYTES + GFX_TEXT_QUEUE_BYTES)
#define GFX_SCRATCH_BYTES 262144u
#define GFX_TILE_COUNT 8192u
#define GFX_TILE_BYTES 32u
#define GFX_BAND_EDGES 32768u /* the longest Blitter command LIBGFX issues (ADR 0030 §6) */
/* The queue's descriptors take a 12 KiB bitmap extent, 1024 bytes by 12 rows, allocated by the
 * session's first gfx_queue_begin and kept until close. */
#define GFX_DESCRIPTOR_BYTES 48u
#define GFX_QUEUE_ROWS (CONS32_GFX_QUEUE_LIMIT * GFX_DESCRIPTOR_BYTES / 1024u)

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} GfxBox;

typedef struct {
    uint32_t base;
    uint32_t stride;
    uint32_t width;
    uint32_t height;
    bool raster;
} GfxSurface;

typedef struct {
    uint32_t base;
    uint32_t xy;
    uint32_t stride;
} GfxOperand;

/* One Blitter command: the argument registers and START, or one queue descriptor. */
typedef struct {
    GfxOperand source;
    GfxOperand destination;
    uint32_t size;
    uint32_t color;
    uint32_t mode;
    uint32_t end;
    uint32_t operation;
} GfxCommand;

/* An expand clipped to the session clip: the kept box, its first column and row in the 1-bit
 * source, and the colours, with CONS32_GFX_TRANSPARENT for a skipped background. */
typedef struct {
    GfxSurface source;
    GfxBox box;
    int32_t column;
    int32_t row;
    uint32_t fg;
    uint32_t bg;
} GfxExpand;

typedef struct {
    uint32_t offset;
    uint32_t size;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t handle;
} GfxBitmap;

typedef struct {
    uint32_t color;
    uint32_t glyphs[8];
    bool valid;
} GfxAtlas;

typedef struct {
    GfxBox areas[CONS32_GFX_DAMAGE_LIMIT];
    uint32_t count;
} GfxDamage;

typedef struct {
    uint32_t mode;
    uint32_t raster;
    uint32_t control;
    uint32_t origin;
    uint32_t clip_origin;
    uint32_t clip_size;
    uint32_t key;
} GfxDisplay;

enum GfxOperation {
    GFX_NONE,
    GFX_OPEN,
    GFX_CLOSE,
    GFX_FRAME,
    GFX_PRESENT,
    GFX_FILL,
    GFX_RECT,
    GFX_LINE,
    GFX_UPLOAD,
    GFX_BLIT,
    GFX_TEXT,
    GFX_COPPER,
    /* A drawing call of the V2 driver that waits for the batch (v2_step.c): job.phase is its
     * GFX_FILL, GFX_RECT, GFX_LINE or GFX_BLIT. */
    GFX_DRAW2
};

typedef struct {
    uint32_t kind;
    uint32_t phase;
    uint32_t wait;
    uint32_t epoch;
    uint32_t result;
    bool cancel;
    bool admitted;
    GfxBox bounds;
    GfxBox original;
    GfxSurface source;
    GfxSurface destination;
    int32_t x;
    int32_t y;
    int32_t source_x;
    int32_t source_y;
    int32_t dx;
    int32_t dy;
    int32_t direction;
    int32_t error;
    int32_t step_x;
    int32_t step_y;
    bool y_major;
    uint32_t color;
    uint32_t column;
    uint32_t row;
    uint32_t stride;
    uint32_t length;
    uint32_t index;
    uint32_t glyph;
    uint32_t atlas;
    uint32_t background;
    bool reverse;
    bool keyed;
    /* Raster text: the expand of a glyph whose box the clip keeps whole, but for its source and
     * column, when `whole_rows` says the clip keeps every row. */
    bool whole_rows;
    GfxCommand command;
} GfxJob;

typedef struct {
    int32_t owner;
    bool opened;
    uint32_t raster;
    uint32_t route;
    uint32_t mode;
    uint32_t front;
    uint32_t flips;
    uint32_t width;
    uint32_t height;
    uint32_t raster_base;
    uint32_t bitmap_generation;
    uint32_t damage_generation;
    bool damage_enumerated;
    uint32_t recent_atlas;
    uint32_t logic;
    uint32_t queue_count;
    uint32_t queue_handle;
    uint32_t queue_base;
    uint32_t queue_job;
    bool queue_open;
    /* A pane session (spec/abi/libgfx-v2.md): the raster is the console's surface in RAM. */
    bool pane;
    /* A pane session or one of the V2 driver: the session has no V1 route, Blitter or mapped
     * graphics memory. One test of it keeps the V1 driver's paths as short as they were when
     * they tested `pane` alone. */
    bool detached;
    uint32_t presents;
    GfxBox drawn;
    bool queue_raster_only;
    GfxDisplay saved;
    GfxBox clip;
    GfxBitmap bitmaps[GFX_BITMAP_LIMIT];
    GfxAtlas atlases[2];
    GfxDamage damage[2];
    GfxJob job;
    /* Last, so the fields that hardware sessions use keep their offsets and short encodings. */
    uint8_t *pane_atlas[2]; /* a pane session's glyph atlases, in the heap */
    Cons32DeviceStatus (*text_step)(const uint8_t *slice); /* the open session's text step */
    bool scene; /* a scene session (spec/abi/libgfx-v2.md#scene-sessions): the scene lease's */
    uint32_t font_glyphs[8]; /* the glyphs whose rows raster text has copied into scratch */
    /* The driver a hardware or scene session bound at open (spec/abi/libgfx-v3.md#the-driver-layer):
     * CONS32_GFX_DRIVER_V1 or _V2, and 0 while closed and in a pane session. */
    uint32_t driver;
} GfxState;

extern GfxState gfx_state;

/* driver.c: the graphics device the machine carries, read from SYSTEM_FEATURES at each call. */
uint32_t gfx_driver_detect(void);
#define GFX_V2() (gfx_state.driver == CONS32_GFX_DRIVER_V2)
/* v2_caps.c: gfx_caps under the V2 driver, after gfx_caps's own checks. */
Cons32DeviceStatus gfx2_caps(Cons32GfxCaps *out);
/* frame_calls.c: a timeout in milliseconds as vertical blanks, rounded up, and the V1 driver's
 * fences restarted for a session that opens. */
uint32_t gfx_timeout_frames(uint32_t timeout_ms);
void gfx_frame_fences_reset(void);

bool gfx_word_pointer(const void *pointer);
bool gfx_word_buffer(const void *pointer, uint32_t length);
bool gfx_input_pointer(const uint8_t *pointer, uint32_t length);
Cons32DeviceStatus gfx_access(void);
Cons32DeviceStatus gfx_idle(void);
void gfx_job_begin(uint32_t kind);
Cons32DeviceStatus gfx_run(const uint8_t *bytes, uint32_t *result);
void gfx_wait(uint32_t wait);
#if __CONS32_PROFILE__
Cons32DeviceStatus gfx_copy_bytes(volatile uint8_t *target, const uint8_t *source, uint32_t length);
Cons32DeviceStatus gfx_write_word(volatile uint32_t *target, uint32_t value);
Cons32DeviceStatus gfx_read_word(const volatile uint32_t *source, uint32_t *out);
#endif

uint32_t gfx_irq_save(void);
void gfx_irq_restore(uint32_t enabled);
uint32_t gfx_flip_count(void);
uint32_t gfx_front(uint32_t status);
bool gfx_routing(uint32_t status);
bool gfx_blitter_busy(void);
/* All route fields come from the library's own adopted page epoch. Under the
 * IRQ guard no guest can schedule new work. Checking the hardware count after
 * the status catches a previously pending flip if it retires during sampling. */
#define GFX_ROUTE_CURRENT(count, expected, mask, status, raster, mode, route)                        \
    (((*CONS32_RASTER_BUFFER_STATUS & (mask)) == (status)) && *CONS32_VIDEO_RASTER == (raster) &&    \
     *CONS32_MODE == (mode) && *CONS32_RASTER_BUFFER_CONTROL == (route) && *(count) == (expected))

bool gfx_epoch_current(void);
Cons32DeviceStatus gfx_guard(bool blit);
/* detached.c: a pane session's or the V2 driver's side of the entries that tested for a pane.
 * GFX_CURRENT is whether the session still has its display, under any driver. */
bool gfx_detached_current(void);
Cons32DeviceStatus gfx_detached_guard(void);
Cons32DeviceStatus gfx_detached_rectangle(uint32_t kind, const GfxBox *original,
                                          const GfxBox *clipped, uint32_t color);
Cons32DeviceStatus gfx_detached_blit(const GfxSurface *source, const GfxSurface *destination,
                                     const GfxBox *box, int32_t source_x, int32_t source_y,
                                     bool keyed, uint32_t key);
Cons32DeviceStatus gfx_detached_text_begin(const GfxBox *text, const GfxBox *clipped,
                                           uint32_t length, uint32_t color, uint32_t background);
Cons32DeviceStatus gfx_detached_raster_copy(int32_t x, int32_t y, const uint8_t *source,
                                            uint32_t stride, uint32_t width, uint32_t height);
/* raster_copy.c: gfx_raster_copy's checks of its rectangle and its source. */
bool gfx_raster_copy_valid(int32_t x, int32_t y, const uint8_t *source, uint32_t stride,
                           uint32_t width, uint32_t height);
#define GFX_CURRENT() (gfx_state.detached ? gfx_detached_current() : gfx_epoch_current())
#define GFX_GUARD_UPLOAD2 0x7fffffff
GfxOperand gfx_operand(const GfxSurface *surface, int32_t x, int32_t y);
Cons32DeviceStatus gfx_start_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color);
Cons32DeviceStatus gfx_issue_blit(uint32_t operation, const GfxOperand *source,
                                  const GfxOperand *destination, uint32_t size, uint32_t color);
/* Writes the argument registers, BLIT_MODE and BLIT_END_XY, then START, once the Blitter and the
 * renderer are idle. Leaves the source registers alone when the operation has no source. */
Cons32DeviceStatus gfx_start_command(const GfxCommand *command);
/* Starts a command from the synchronous calls, sleeping while the Blitter is busy. */
Cons32DeviceStatus gfx_issue_command(const GfxCommand *command);
/* Sleeps until the Blitter is idle. */
Cons32DeviceStatus gfx_drain(void);
bool gfx_queue_try_seq(uint32_t flags, Cons32DeviceStatus *status);
void gfx_descriptor_store(volatile uint32_t *d, const GfxCommand *command);
void gfx_queue_close_seq(void);
/* queue.c: the checks of a queued copy, fill or keyed copy, which both drivers make. */
bool gfx_queue_rectangles_valid(const Cons32GfxBlit *blit, uint32_t op);

typedef struct {
    uint32_t handle, target_frame;
    bool display, started;
} GfxPreparedJob;

extern GfxPreparedJob gfx_prepared_job;
#define GFX_PREPARED_TILES_BUSY (gfx_prepared_job.started && !gfx_prepared_job.display)
#define GFX_PREPARED_BANK_BUSY (gfx_prepared_job.started && gfx_prepared_job.display)
bool gfx_prepared_available(void);
void gfx_prepared_reset(void);

#define GFX_RENDER_IDLE 0u
#define GFX_RENDER_BUSY 1u
#define GFX_RENDER_READY 2u

bool gfx_signed_half(int32_t value);
Cons32DeviceStatus gfx_scene_guard(void);
void gfx_copper_reset(void);
void gfx_scene_reset(void);
/* scene_session.c: the scene lease's session, and the checks of whose the scene engine is. */
Cons32DeviceStatus gfx_scene_owned(void);
Cons32DeviceStatus gfx_scene_idle(void);
Cons32DeviceStatus gfx_scene_open(uint32_t mode);
Cons32DeviceStatus gfx_scene_close(void);
Cons32DeviceStatus gfx_scene_wait_frame(uint32_t *frame);
Cons32DeviceStatus gfx_copper_idle(uint32_t domain);
void gfx_release_keeping_scene(void);

bool gfx_coordinates(int32_t x, int32_t y);
bool gfx_area_valid(int32_t x, int32_t y, uint32_t width, uint32_t height);
GfxBox gfx_box(int32_t x, int32_t y, uint32_t width, uint32_t height);
GfxBox gfx_intersect(const GfxBox *a, const GfxBox *b);
bool gfx_empty(const GfxBox *box);
GfxSurface gfx_raster_surface(void);
bool gfx_surface(uint32_t handle, GfxSurface *surface);
void gfx_damage_reset(void);
void gfx_damage_advance(void);
void gfx_atlas_reset(void);

Cons32DeviceStatus gfx_session_step(void);
void gfx_controls_restore(void);
/* session.c and present.c: a pending result that waits for wait, and the frame and present
 * steps. */
Cons32DeviceStatus gfx_waiting(uint32_t wait);
Cons32DeviceStatus gfx_frame_step(GfxJob *job);
Cons32DeviceStatus gfx_present_step(void);
Cons32DeviceStatus gfx_raster_step(void);
uint32_t gfx_pixel_address(int32_t x, int32_t y);
void gfx_span(uint32_t address, uint32_t width, uint32_t color);
uint32_t gfx_logic(uint32_t old, uint32_t incoming);
void gfx_plot(uint32_t address, uint32_t value);
void gfx_span_logic(uint32_t address, uint32_t width, uint32_t color);
Cons32DeviceStatus gfx_fill_batch(void);
Cons32DeviceStatus gfx_blit_step(void);
uint32_t gfx_band_rows(uint32_t width, uint32_t remaining, uint32_t operands);
uint32_t gfx_band_rows_of(uint32_t row_edges, uint32_t remaining);
uint32_t gfx_row_transfers(uint32_t bytes);
bool gfx_blit_clip(const Cons32GfxBlit *request, GfxSurface *source, GfxSurface *destination,
                   GfxBox *box, int32_t *source_x, int32_t *source_y);
Cons32DeviceStatus gfx_line_step(void);
/* Whether a line from (x0, y0) to (x1, y1) runs as one Blitter command, and that command. */
bool gfx_line_hardware(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
GfxCommand gfx_line_command(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
void gfx_regions_reset(void);
bool gfx_expand_resolve(int32_t x, int32_t y, uint32_t handle, uint32_t w, uint32_t h,
                        uint32_t fg, uint32_t bg, GfxExpand *e);
bool gfx_expand_hardware(const GfxExpand *e);
uint32_t gfx_expand_band(const GfxExpand *e, uint32_t row, GfxCommand *command);
/* Up to GFX_BATCH pixels of row `y` of an expand's clipped box from column `u`, with the CPU. */
void gfx_expand_pixels(const GfxExpand *e, int32_t y, uint32_t u, uint32_t count);
Cons32DeviceStatus gfx_band_done(uint32_t width, uint32_t height, uint32_t operands);
Cons32DeviceStatus gfx_upload_step(const uint8_t *slice);
uint32_t gfx_upload_length(void);
uint32_t gfx_upload_offset(void);
Cons32DeviceStatus gfx_text_step(const uint8_t *slice);
/* text.c and text_queue.c: a glyph's 1-bit rows in scratch, and a whole string as one queue. */
Cons32DeviceStatus gfx_font_load(uint32_t glyph);
#define GFX_FONT_LOADED(glyph) ((gfx_state.font_glyphs[(glyph) / 32u] >> ((glyph) & 31u)) & 1u)
bool gfx_text_queue_fits(const GfxJob *job);
Cons32DeviceStatus gfx_text_queue(GfxJob *job, const uint8_t *glyphs);
Cons32DeviceStatus gfx_copper_step(void);
/* One stepper batch of a line on the CPU, in the session's clip and logic mode. */
Cons32DeviceStatus gfx_line_cpu(GfxJob *job);
void gfx_line_setup(GfxJob *job, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
void gfx_line_advance(GfxJob *job);

#include "pane.h"
#include "v2_internal.h"

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
