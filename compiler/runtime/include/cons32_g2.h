/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_G2_H
#define CONS32_G2_H

#include <cons32_device.h>
#include <cons32_gfx_values.h>

/* LIBG2, the V2 graphics library (spec/abi/libg2-v1.md). A program links it instead of LIBGFX,
 * never both. Its open fails on a V1 machine with CONS32_DEVICE_FAULT_UNAVAILABLE. */

#define CONS32_G2_VERSION 1u

/* g2_open: the raster mode and the display flags, whose values are LIBGFX v1's. */
#define CONS32_G2_1024 0u
#define CONS32_G2_640 1u
#define CONS32_G2_TEXT_OVERLAY 1u
#define CONS32_G2_HIDDEN 2u

/* g2_submit's flags, g2_frame_wait's events and a draw command's source for the screen. */
#define CONS32_G2_FLIP 1u
#define CONS32_G2_WAIT 2u
#define CONS32_G2_NOWAIT 4u
#define CONS32_G2_REBUILD 8u
#define CONS32_G2_STARTED 1u
#define CONS32_G2_PUBLISHED 2u
#define CONS32_G2_FRONT 0xFFFFFFFFu

/* Draw commands: the op, the hide bit of `mode` and the opaque bit of an expand's colour. */
#define CONS32_G2_OP_CLIP 1u
#define CONS32_G2_OP_FILL 2u
#define CONS32_G2_OP_COPY 3u
#define CONS32_G2_OP_KEY 4u
#define CONS32_G2_OP_EXPAND 5u
#define CONS32_G2_OP_LINE 6u
#define CONS32_G2_OP_TEXT 7u
#define CONS32_G2_HIDE 0x80u
#define CONS32_G2_OPAQUE 0x10000u
#define CONS32_G2_TEXT_CAPACITY 128u

/* The glyph plane's cells, as LIBGFX v1's. */
#define CONS32_G2_GLYPH_8X16 0u
#define CONS32_G2_GLYPH_8X8 1u
#define CONS32_G2_GLYPH_16X16 2u

/* Assets, their surface formats in bits a pixel, the palettes and raw list mode. */
#define CONS32_G2_ASSET_PAGE 1u
#define CONS32_G2_1BPP 1u
#define CONS32_G2_8BPP 8u
#define CONS32_G2_PALETTE_RASTER 0u
#define CONS32_G2_PALETTE_SCENE 1u
#define CONS32_G2_RAW_REPEAT 1u
#define CONS32_G2_RAW_FLIP_RASTER 2u
#define CONS32_G2_RAW_FLIP_SCENE 4u

/* The library version, the four memory sizes, the asset heap's free bytes, the transfers one
 * pass holds and the session's graphics epoch. */
typedef struct {
    uint32_t version, tram_input, tram_map, tram_output, vram, asset_free, pass_transfers, epoch;
} Cons32G2Caps;

/* The frame in flight (state, fences, cost, remaining edges, deferred) and the last submit. A
 * refused submit's `refusal` is the device's code in bits 7:0 and the refused command's list
 * node, from 0, in bits 31:16 (0xFFFF for none); 0 otherwise. */
typedef struct {
    uint32_t state, issued, started, published, cost, remaining, deferred;
    uint32_t passes, commands, transfers, submit_cost, text_bytes, bank_words, refusal;
} Cons32G2Frame;

/* The five presentation registers. */
typedef struct {
    uint32_t control, origin, clip_origin, clip_size, key;
} Cons32G2Present;

/* A raster region: screen rectangle, framebuffer source and scroll, each 0 to 65,535. */
typedef struct {
    uint32_t x, y, w, h, source_x, source_y, scroll_x, scroll_y;
} Cons32G2Region;

/* The glyph plane: enabled, the cell size, the font base in glyphs and the origin. */
typedef struct {
    uint32_t enabled, cell, font;
    int32_t origin_x, origin_y;
} Cons32G2Glyphs;

/* An asset's extent, its surface description and whether it is lost. */
typedef struct {
    uint32_t vram, bytes, width, height, stride, format, lost;
} Cons32G2Asset;

/* What a submit of a list would take. */
typedef struct {
    uint32_t passes, commands, transfers, cost;
} Cons32G2Measure;

/* One draw command, 40 bytes, in the program's memory and linked by the program. */
typedef struct Cons32G2Cmd {
    struct Cons32G2Cmd *next; /* the program's link; NULL ends the list */
    uint8_t op;               /* CONS32_G2_OP_* */
    uint8_t mode;             /* logic mode 0 to 3; CONS32_G2_HIDE hides the command */
    uint16_t reserved;        /* zero */
    int16_t x, y;             /* destination origin on the raster */
    int16_t w, h;             /* size; the end point for a line */
    uint32_t color;
    uint32_t source;          /* an asset, CONS32_G2_FRONT, or a text command's glyphs */
    int16_t sx, sy;           /* source origin; a text command's count and capacity */
    uint32_t lib[3];          /* the library's; zero when the command is made */
} Cons32G2Cmd;

typedef struct {
    Cons32G2Cmd *first;
    uint32_t lib[4];
} Cons32G2List;

/* Sessions. */
Cons32DeviceStatus g2_open(uint32_t mode, uint32_t flags);
Cons32DeviceStatus g2_close(void);
Cons32DeviceStatus g2_caps(Cons32G2Caps *out);
Cons32DeviceStatus g2_restore(void);

/* Frames, fences and waits. */
Cons32DeviceStatus g2_submit(Cons32G2List *list, uint32_t flags, uint32_t *fence);
Cons32DeviceStatus g2_frame_wait(uint32_t fence, uint32_t event, uint32_t timeout_ms);
Cons32DeviceStatus g2_frame_status(Cons32G2Frame *out);

/* The draw list and text. */
Cons32DeviceStatus g2_list_init(Cons32G2List *list);
Cons32DeviceStatus g2_list_measure(const Cons32G2List *list, Cons32G2Measure *out);
Cons32DeviceStatus g2_text_atlas(uint32_t lines);
Cons32DeviceStatus g2_font_reload(void);

/* Palette and display. */
Cons32DeviceStatus g2_palette_set(uint32_t which, uint32_t first, const uint32_t *rgb,
                                  uint32_t count);
Cons32DeviceStatus g2_palette_get(uint32_t which, uint32_t first, uint32_t *rgb, uint32_t count);
Cons32DeviceStatus g2_present(const Cons32G2Present *p);
Cons32DeviceStatus g2_region_set(uint32_t index, const Cons32G2Region *r);
Cons32DeviceStatus g2_glyphs(const Cons32G2Glyphs *config);
Cons32DeviceStatus g2_glyph_cells(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t count);
Cons32DeviceStatus g2_glyph_rows(uint32_t x, uint32_t y, const uint32_t *cells, uint32_t stride,
                                 uint32_t count, uint32_t rows);
Cons32DeviceStatus g2_glyph_move(uint32_t dx, uint32_t dy, uint32_t sx, uint32_t sy, uint32_t w,
                                 uint32_t h);
Cons32DeviceStatus g2_glyph_load(uint32_t first, const uint8_t *bits, uint32_t bytes);
Cons32DeviceStatus g2_glyph_read(uint32_t offset, uint8_t *bytes, uint32_t length);
Cons32DeviceStatus g2_font_read(uint32_t first, uint8_t *rows, uint32_t glyphs);
Cons32DeviceStatus g2_copper_commit(const uint32_t *moves, uint32_t count);
Cons32DeviceStatus g2_copper_disable(void);

/* Assets. */
Cons32DeviceStatus g2_asset_alloc(uint32_t bytes, uint32_t flags, uint32_t *asset);
Cons32DeviceStatus g2_asset_free(uint32_t asset);
Cons32DeviceStatus g2_asset_info(uint32_t asset, Cons32G2Asset *out);
Cons32DeviceStatus g2_asset_upload(uint32_t asset, uint32_t offset, const uint8_t *bytes,
                                   uint32_t length, uint32_t *done);
Cons32DeviceStatus g2_asset_surface(uint32_t asset, uint32_t width, uint32_t height,
                                    uint32_t stride, uint32_t format);

/* Raw list mode. */
Cons32DeviceStatus g2_raw_begin(void);
Cons32DeviceStatus g2_raw_words(uint32_t first, const uint32_t *words, uint32_t count);
Cons32DeviceStatus g2_raw_slot(uint32_t slot, const uint32_t *words);
Cons32DeviceStatus g2_raw_commit(uint32_t flags, uint32_t *fence);
Cons32DeviceStatus g2_raw_result(uint32_t *code, uint32_t *index, uint32_t *cost);
Cons32DeviceStatus g2_raw_stop(void);
Cons32DeviceStatus g2_raw_end(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
