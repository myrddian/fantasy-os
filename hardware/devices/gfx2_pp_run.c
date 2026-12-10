/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_pp.h"

#include <stddef.h>

/* The rectangle runner (pixel-processor ISA v1, §Lanes and groups, §Lane state; rulings D8 and
 * D11). The model runs the program once per active pixel, which lane independence makes equal
 * to a run per group. A run reads the band's output buffer and the row table through raw V2
 * pointers, each formed only after its offset is checked in 64 bits, and writes only the band's
 * buffer; ENDB stores it. */

#define ROWTAB_WORD_BYTES 4

/* Row y of the table holds k words at BASE + y x STRIDE. ROWTAB kept 4 x k within the row's
 * bytes, and the surface check kept the extent inside input TRAM; a word that failed either
 * guard would leave its uniform alone. A word may sit at any byte address (ruling D11). */
static void row_override(const Gfx2Cp *cp, uint32_t y, uint32_t *uniform)
{
    Gfx2Surface table;
    if (!gfx2_surface_read(cp->set, cp->rowtab.slot, &table) || y >= table.height ||
        table.space != GFX2_SPACE_INPUT) {
        return;
    }
    uint64_t row = (uint64_t)table.base + (uint64_t)y * table.stride;
    uint64_t extent = (uint64_t)table.base + (uint64_t)(table.height - 1) * table.stride +
                      table.row_bytes;
    uint64_t space = reg_read(cp->memory, TRAM_INPUT_BYTES);
    const uint8_t *input = cp->memory + gfx2_offset_tram_input(cp->memory);
    for (uint32_t j = 0; j < cp->rowtab.count; j++) {
        uint64_t end = row + ROWTAB_WORD_BYTES * (uint64_t)(j + 1);
        uint32_t target = cp->rowtab.first + j;
        if (end <= extent && end <= space && target < GFX2_UNIFORMS) {
            uniform[target] = le_read(input + end - ROWTAB_WORD_BYTES);
        }
    }
}

void gfx2_pp_row_uniforms(const Gfx2Cp *cp, uint32_t y, Gfx2PpRow *row)
{
    row->cp = cp;
    for (uint32_t i = 0; i < GFX2_UNIFORMS; i++) {
        row->uniform[i] = cp->uniform[i];
    }
    if (cp->rowtab.enabled && cp->memory != NULL) {
        row_override(cp, y, row->uniform);
    }
}

/* NOP gives nothing and DST the byte before the run. The TRAM fetches arrive with the fetch
 * slot; until then a sample is transparent. */
uint32_t gfx2_pp_fetch(const Gfx2PpRow *row, uint32_t fetch, const Gfx2Lane *lane)
{
    (void)row;
    switch (GFX2_FETCH_FOP(fetch)) {
    case GFX2_FOP_DST:
        return lane->before;
    default:
        return 0;
    }
}

/* One run: registers zero and P set, then each word's FETCH and its ALU. */
static void lane_run(const Gfx2PpRow *row, const Gfx2PpWord *words, uint32_t count,
                     Gfx2Lane *lane)
{
    for (uint32_t j = 0; j < count; j++) {
        uint32_t fetch = words[j].fetch;
        if (GFX2_FETCH_FOP(fetch) != GFX2_FOP_NOP) {
            lane->r[GFX2_FETCH_RD(fetch)] = gfx2_pp_fetch(row, fetch, lane);
        }
        gfx2_pp_alu(row, words[j].alu, lane);
    }
}

/* The pixels [x0, x1) of target row y, whose bytes start at line. */
static void row_run(const Gfx2PpRow *row, const Gfx2PpWord *words, const Gfx2Rect *rect,
                    int32_t y, uint8_t *line)
{
    uint32_t count = row->cp->program.count;
    for (int32_t x = rect->x0; x < rect->x1; x++) {
        Gfx2Lane lane = {.p = true, .x = x, .y = y, .before = line[x]};
        lane_run(row, words, count, &lane);
        if (lane.wrote) {
            line[x] = (uint8_t)lane.out;
        }
    }
}

/* The rectangle is clipped to the target and the band, so a pixel is at buffer byte
 * (y - top) x Wp + x, and BANDS kept rows x Wp inside the buffer. The guards restate that in 64
 * bits before a pointer is formed: a row that failed one would draw nothing. */
void gfx2_pp_draw(const Gfx2Cp *cp, const Gfx2Rect *rect)
{
    uint32_t count = cp->program.count;
    if (cp->memory == NULL || !cp->band.open || count < 1 || count > GFX2_PROGRAM_WORDS_MAX) {
        return;
    }
    int64_t top = gfx2_band_top(cp);
    uint64_t pitch = gfx2_band_pitch(cp);
    uint64_t space = reg_read(cp->memory, TRAM_OUTPUT_BYTES);
    if (rect->x0 < 0 || rect->x0 >= rect->x1 || (uint64_t)rect->x1 > pitch || rect->y0 < top) {
        return;
    }
    Gfx2PpWord words[GFX2_PROGRAM_WORDS_MAX];
    for (uint32_t j = 0; j < count; j++) {
        words[j] = gfx2_program_word(cp->set, cp->program.first, j);
    }
    uint8_t *buffer = gfx2_band_buffer(cp);
    for (int32_t y = rect->y0; y < rect->y1; y++) {
        uint64_t line = (uint64_t)(y - top) * pitch;
        if (line + (uint64_t)rect->x1 > space) {
            return;
        }
        Gfx2PpRow row;
        gfx2_pp_row_uniforms(cp, (uint32_t)y, &row);
        row_run(&row, words, rect, y, buffer + line);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
