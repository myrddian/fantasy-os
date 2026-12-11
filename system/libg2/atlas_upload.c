/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"
#include "atlas.h"

/* Uploads to the atlas copy a submit names (spec/abi/libg2-v1.md#text-commands). Each place
 * stale in that copy is drawn from the glyphs it holds and the font cache, a row at a time: the
 * place's 16 rows are 128 bytes apart in the copy, so each row is one chunk in its own guarded
 * span (asset_upload.c). The copy is not named by the active set, since the last committed frame
 * named the other, and no commit is pending once the slot is free, so no upload is locked. */

static uint32_t row_words[G2_LINE_BYTES / 4u];

/* Place `place`'s 16 rows to copy `copy`. */
static Cons32DeviceStatus place_upload(const G2Place *place, uint32_t copy, uint32_t *bytes)
{
    static const uint8_t *columns[G2_LINE_BYTES];
    const uint8_t *held = g2_atlas.glyphs + place->line * G2_LINE_BYTES + place->offset;
    uint8_t *row = (uint8_t *)row_words;
    uint32_t vram = g2_atlas.vram[copy] + place->line * G2_LINE_BYTES * G2_GLYPH_ROWS +
                    place->offset;
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    for (uint32_t c = 0; c < place->width; c++) {
        columns[c] = g2_font_rows(held[c]);
    }
    for (uint32_t r = 0; r < G2_GLYPH_ROWS && status == CONS32_DEVICE_OK; r++) {
        for (uint32_t c = 0; c < place->width; c++) {
            row[c] = columns[c][r];
        }
        status = g2_upload_chunk(vram + r * G2_LINE_BYTES, row, place->width);
        if (status == CONS32_DEVICE_OK) {
            *bytes += place->width;
        }
    }
    return status;
}

/* Every place stale in the current copy, when the submit names the atlas. A place stays stale
 * until all its rows are sent, so a submit that stops here sends it whole next time. */
Cons32DeviceStatus g2_atlas_upload(uint32_t *bytes)
{
    uint32_t copy = g2_atlas.current;
    uint8_t bit = (uint8_t)(1u << copy);
    Cons32DeviceStatus status = CONS32_DEVICE_OK;

    if (!g2_atlas.naming) {
        return status;
    }
    for (uint32_t i = 0; i < g2_atlas.places_taken && g2_atlas.stale[copy] != 0; i++) {
        G2Place *place = &g2_atlas.places[i];
        if ((place->stale & bit) == 0) {
            continue;
        }
        status = place_upload(place, copy, bytes);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        place->stale &= (uint8_t)~bit;
        g2_atlas.stale[copy]--;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
