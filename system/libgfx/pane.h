/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBGFX_PANE_H
#define CONS32_LIBGFX_PANE_H

/* The pane backend (spec/abi/libgfx-v2.md), included by internal.h after its types.
 * gfx_hardware_idle is gfx_idle for the calls that need the graphics hardware, and refuses them
 * in a pane session. */

Cons32DeviceStatus gfx_hardware_idle(void);
bool gfx_pane_console(void);
Cons32DeviceStatus gfx_pane_open(uint32_t mode);
Cons32DeviceStatus gfx_pane_close(void);
Cons32DeviceStatus gfx_pane_present(uint32_t *fence);
Cons32DeviceStatus gfx_pane_wait_frame(uint32_t *frame);
Cons32DeviceStatus gfx_pane_palette_set(uint32_t index, uint32_t rgb);
void gfx_pane_mark(const GfxBox *box);

Cons32DeviceStatus gfx_pane_fill(const GfxBox *clipped, uint32_t color);
Cons32DeviceStatus gfx_pane_rect(const GfxBox *original, const GfxBox *clipped, uint32_t color);
Cons32DeviceStatus gfx_pane_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);

/* Text: begin records the job, each step draws one glyph, and finish draws the rest at once. */
Cons32DeviceStatus gfx_pane_text_begin(const GfxBox *text, const GfxBox *clipped, uint32_t length,
                                       uint32_t color, uint32_t background);
Cons32DeviceStatus gfx_pane_text_step(const uint8_t *slice);
Cons32DeviceStatus gfx_pane_text_finish(const uint8_t *glyphs);

/* The glyph atlases: a slot per colour pair, its expanded glyphs, and freeing both. */
#define GFX_PANE_NO_ATLAS 2u
const uint32_t *gfx_pane_row_masks(void);
uint32_t gfx_pane_atlas_key(uint32_t fg);
uint32_t gfx_pane_atlas(uint32_t fg, uint32_t bg);
const uint8_t *gfx_pane_atlas_glyph(uint32_t slot, uint32_t glyph);
void gfx_pane_atlas_drop(void);

uint32_t gfx_pane_memory(uint32_t size);
void gfx_pane_release(GfxBitmap *entry);
void gfx_pane_release_all(void);
Cons32DeviceStatus gfx_pane_blit(const GfxSurface *source, const GfxSurface *destination,
                                 const GfxBox *box, int32_t source_x, int32_t source_y,
                                 bool keyed, uint32_t key);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
