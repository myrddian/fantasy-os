/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIBG2_ATLAS_H
#define CONS32_LIBG2_ATLAS_H

/* Text commands (spec/abi/libg2-v1.md#text-commands): the font cache, the atlas and the TEXT
 * emit. */

#include "internal.h"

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
    uint8_t capacity; /* the capacity the place was taken for */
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

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
