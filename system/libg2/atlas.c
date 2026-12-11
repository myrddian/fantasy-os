/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "atlas.h"

#include <stdlib.h>
#include <string.h>

/* The text atlas (spec/abi/libg2-v1.md#text-commands, design ruling V3): two equal page-aligned
 * extents of the asset heap, each a 1 bpp surface 1,024 pixels wide, 128 bytes a row and 16 rows
 * a line. A text command's place is 4 x ceil(capacity / 4) bytes of one line, taken first fit
 * when the command first appears in a submitted list and never given back until the next
 * g2_text_atlas. The program's heap holds the glyph each place's column last held, the bytes
 * taken in each line and the places with their stale marks, one for each copy. A copy's image
 * of a place equals the glyphs held unless the place is stale in that copy. A submit names one
 * copy, the one the last committed frame did not, and uploads its stale places before its first
 * pass (atlas_upload.c). */

G2Atlas g2_atlas;

static void release(void)
{
    free(g2_atlas.glyphs);
    free(g2_atlas.used);
    free(g2_atlas.places);
    g2_atlas.glyphs = NULL;
    g2_atlas.used = NULL;
    g2_atlas.places = NULL;
}

/* At the open: the asset heap was emptied with it. */
void g2_atlas_reset(void)
{
    release();
    uint32_t generation = g2_atlas.generation;
    memset(&g2_atlas, 0, sizeof(g2_atlas));
    g2_atlas.generation = generation; /* a command placed in an earlier session is not placed */
    g2_atlas.font = 1u;
    g2_atlas.named = G2_ATLAS_NONE;
}

/* Every place stale in both copies: the font changed, or the copies' bytes were lost. */
void g2_atlas_changed(void)
{
    g2_atlas.font = g2_atlas.font + 1u != 0 ? g2_atlas.font + 1u : 1u;
}

/* The old atlas is given back unless a frame in flight names it. */
static Cons32DeviceStatus atlas_free(void)
{
    uint32_t stamp;

    for (uint32_t copy = 0; copy < 2u && g2_atlas.lines != 0; copy++) {
        if (gfx2_flight_names(g2_atlas.vram[copy], &stamp)) {
            return CONS32_DEVICE_BUSY;
        }
    }
    for (uint32_t copy = 0; copy < 2u; copy++) {
        G2Asset *entry = g2_asset_entry(g2_atlas.asset[copy]);
        if (entry != NULL) {
            entry->handle = 0;
        }
        g2_atlas.asset[copy] = 0;
    }
    release();
    g2_atlas.lines = 0;
    return CONS32_DEVICE_OK;
}

static bool atlas_take(uint32_t lines)
{
    uint32_t bytes = lines * G2_LINE_BYTES * G2_GLYPH_ROWS;

    for (uint32_t copy = 0; copy < 2u; copy++) {
        g2_atlas.asset[copy] = g2_asset_take(bytes, CONS32_G2_ASSET_PAGE);
        if (g2_atlas.asset[copy] == 0) {
            return false;
        }
        g2_atlas.vram[copy] = g2_asset_entry(g2_atlas.asset[copy])->vram;
    }
    g2_atlas.glyphs = calloc(lines, G2_LINE_BYTES);
    g2_atlas.used = calloc(lines, 1u);
    g2_atlas.places = calloc(lines * G2_LINE_PLACES, sizeof(G2Place));
    return g2_atlas.glyphs != NULL && g2_atlas.used != NULL && g2_atlas.places != NULL;
}

Cons32DeviceStatus g2_text_atlas(uint32_t lines)
{
    if (!g2_state.open || g2_state.owner != TaskId() || lines == 0 || lines > G2_ATLAS_LINES) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = atlas_free();
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!atlas_take(lines)) {
        (void)atlas_free();
        return CONS32_DEVICE_NO_SPACE;
    }
    g2_atlas.lines = lines;
    g2_atlas.places_taken = 0;
    g2_atlas.stale[0] = 0;
    g2_atlas.stale[1] = 0;
    g2_atlas.generation = g2_atlas.generation + 1u != 0 ? g2_atlas.generation + 1u : 1u;
    g2_atlas_changed();
    return CONS32_DEVICE_OK;
}

/* A submit names the copy the last committed frame did not. */
void g2_atlas_begin(void)
{
    g2_atlas.current = g2_atlas.named == 0 ? 1u : 0u;
    g2_atlas.naming = false;
}

/* A pass of the submit was committed: the active set names the current copy, or no copy. */
void g2_atlas_committed(void)
{
    g2_atlas.named = g2_atlas.naming ? g2_atlas.current : G2_ATLAS_NONE;
}

static void mark(G2Place *place)
{
    for (uint32_t copy = 0; copy < 2u; copy++) {
        if ((place->stale & (1u << copy)) == 0) {
            place->stale |= (uint8_t)(1u << copy);
            g2_atlas.stale[copy]++;
        }
    }
}

/* A new place of `width` bytes, first fit over the lines; NULL when no line has room. */
static G2Place *place_new(uint32_t capacity)
{
    uint32_t width = 4u * ((capacity + 3u) / 4u);

    for (uint32_t line = 0; line < g2_atlas.lines; line++) {
        if (G2_LINE_BYTES - g2_atlas.used[line] >= width) {
            G2Place *place = &g2_atlas.places[g2_atlas.places_taken++];
            place->line = (uint16_t)line;
            place->offset = g2_atlas.used[line];
            place->width = (uint8_t)width;
            place->capacity = (uint8_t)capacity;
            place->stale = 0;
            g2_atlas.used[line] = (uint8_t)(g2_atlas.used[line] + width);
            return place;
        }
    }
    return NULL;
}

/* The command's place, taken now if it has none in this atlas (its library words: the atlas
 * generation, the place, the font generation it was compared at). Its first `count` glyphs are
 * compared with what the place holds; where they differ, or the font changed, they are kept and
 * the place is stale in both copies. NO_SPACE without an atlas or room in it. */
Cons32DeviceStatus g2_atlas_place(Cons32G2Cmd *cmd, uint32_t capacity, uint32_t count,
                                  const G2Place **out)
{
    G2Place *place;

    if (g2_atlas.lines == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }
    if (cmd->lib[0] == g2_atlas.generation && cmd->lib[1] < g2_atlas.places_taken) {
        place = &g2_atlas.places[cmd->lib[1]];
        if (g2_debug && capacity > place->capacity) {
            return CONS32_DEVICE_INVALID; /* the capacity is fixed by the first submit */
        }
    } else {
        place = place_new(capacity);
        if (place == NULL) {
            return CONS32_DEVICE_NO_SPACE;
        }
        cmd->lib[0] = g2_atlas.generation;
        cmd->lib[1] = (uint32_t)(place - g2_atlas.places);
        cmd->lib[2] = 0;
    }
    if (count > place->width) {
        count = place->width; /* a release build's count past the capacity */
    }
    uint8_t *held = g2_atlas.glyphs + place->line * G2_LINE_BYTES + place->offset;
    const uint8_t *glyphs = (const uint8_t *)cmd->source;
    if (cmd->lib[2] != g2_atlas.font || memcmp(held, glyphs, count) != 0) {
        memcpy(held, glyphs, count);
        cmd->lib[2] = g2_atlas.font;
        mark(place);
    }
    g2_atlas.naming = true;
    *out = place;
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
