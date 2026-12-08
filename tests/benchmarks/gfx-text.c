/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_copper_blitter.h>
#include <cons32_gfx.h>
#include <kernel.h>

/* Raster text in a BUFFERED_1024 session, measured and never asserted (run by gfx-text.sh).
 * `gfx_text` is timed beside the same 40 glyphs drawn by Blitter v2 expand from a 1-bit copy of
 * each glyph in scratch, one synchronous `gfx_expand` a glyph and as one descriptor queue. Each
 * case is the least of RUNS runs of `TimeEdges` around the calls; interrupts stay on. A row is
 * `gt name edges extra`: extra is edges a glyph, or for a queue the edges until submit returned. */
#define REQUIRE(x) do { if (!(x)) { Print("gt fail %d\n", __LINE__); return 1; } } while (0)
#define RUNS 3u
#define COUNT 40u
#define FG 15u
#define BG 1u

static const uint8_t line[COUNT + 1] = "The quick brown fox jumps over the lazy ";
static uint32_t handles[256];
static Cons32GfxBlit entries[COUNT];

/* A 1-bit scratch bitmap of each glyph the line uses, 8 × 16, from Font RAM. */
static int32_t load_glyphs(void)
{
    uint8_t rows[64];
    for (uint32_t i = 0; i < COUNT; ++i) {
        uint32_t g = line[i];
        if (handles[g] != 0) {
            continue;
        }
        for (uint32_t r = 0; r < 16u; ++r) {
            rows[r * 4u] = CONS32_FONT_RAM[g * 16u + r];
        }
        REQUIRE(gfx_bitmap_alloc(1, 16, &handles[g]) == CONS32_DEVICE_OK);
        REQUIRE(gfx_bitmap_upload(handles[g], rows, sizeof(rows), 4) == CONS32_DEVICE_OK);
    }
    return 0;
}

/* Rows are printed after close, so the console is back when they are written. */
typedef struct {
    const char *name;
    uint32_t edges;
    uint32_t extra;
} Row;

static Row rows[16];
static uint32_t row_count;

static void report(const char *name, uint32_t edges, uint32_t extra)
{
    Row *row = &rows[row_count++];
    row->name = name;
    row->edges = edges;
    row->extra = extra;
}

static uint32_t keep(uint32_t best, uint32_t start)
{
    uint32_t edges = TimeEdges() - start;
    return edges < best ? edges : best;
}

static int32_t text_case(const char *name, uint32_t bg, bool cold, uint32_t logic)
{
    uint32_t best = 0xffffffffu;
    REQUIRE(gfx_blit_mode(logic) == CONS32_DEVICE_OK);
    for (uint32_t run = 0; run < RUNS; ++run) {
        if (cold) {
            REQUIRE(gfx_font_reload() == CONS32_DEVICE_OK);
        }
        uint32_t start = TimeEdges();
        REQUIRE(gfx_text(16, (int32_t)(16u + 20u * run), line, COUNT, FG, bg) == CONS32_DEVICE_OK);
        best = keep(best, start);
    }
    REQUIRE(gfx_blit_mode(CONS32_GFX_REPLACE) == CONS32_DEVICE_OK);
    report(name, best, best / COUNT);
    return 0;
}

static int32_t expand_case(const char *name, uint32_t bg)
{
    uint32_t best = 0xffffffffu;
    for (uint32_t run = 0; run < RUNS; ++run) {
        int32_t y = (int32_t)(100u + 20u * run);
        uint32_t start = TimeEdges();
        for (uint32_t i = 0; i < COUNT; ++i) {
            REQUIRE(gfx_expand((int32_t)(16u + 8u * i), y, handles[line[i]], 8, 16, FG, bg) ==
                    CONS32_DEVICE_OK);
        }
        best = keep(best, start);
    }
    report(name, best, best / COUNT);
    return 0;
}

/* The CPU's part ends when submit returns; the Blitter's when BlitWait does. */
static int32_t queue_case(const char *name, uint32_t key)
{
    uint32_t submit = 0xffffffffu;
    uint32_t done = 0xffffffffu;
    for (uint32_t run = 0; run < RUNS; ++run) {
        uint32_t start = TimeEdges();
        REQUIRE(gfx_queue_begin() == CONS32_DEVICE_OK);
        for (uint32_t i = 0; i < COUNT; ++i) {
            Cons32GfxBlit *e = &entries[i];
            e->source = handles[line[i]];
            e->destination = CONS32_GFX_RASTER;
            e->source_x = 0;
            e->source_y = 0;
            e->destination_x = (int32_t)(16u + 8u * i);
            e->destination_y = (int32_t)(200u + 20u * run);
            e->width = 8;
            e->height = 16;
            e->key = key;
            REQUIRE(gfx_queue_add(e, CONS32_GFX_QUEUE_EXPAND) == CONS32_DEVICE_OK);
        }
        REQUIRE(gfx_queue_submit(0) == CONS32_DEVICE_OK);
        submit = keep(submit, start);
        REQUIRE(BlitWait() == 0);
        done = keep(done, start);
    }
    report(name, done, submit);
    return 0;
}

/* BLIT_EDGES of one glyph at an even column, read back after the call. */
static int32_t glyph_edges(void)
{
    REQUIRE(gfx_text(512, 400, line, 1, FG, CONS32_GFX_TRANSPARENT) == CONS32_DEVICE_OK);
    uint32_t text = *CONS32_BLIT_EDGES;
    REQUIRE(gfx_expand(520, 400, handles[line[0]], 8, 16, FG, CONS32_GFX_TRANSPARENT) ==
            CONS32_DEVICE_OK);
    report("blit_edges_text_expand", text, *CONS32_BLIT_EDGES);
    return 0;
}

static int32_t run(void)
{
    REQUIRE(gfx_open(CONS32_GFX_BUFFERED_1024, 0) == CONS32_DEVICE_OK);
    REQUIRE(gfx_fill(0, 0, 1024, 768, 0) == CONS32_DEVICE_OK);
    REQUIRE(load_glyphs() == 0);
    REQUIRE(text_case("text_transparent", CONS32_GFX_TRANSPARENT, false, 0) == 0);
    REQUIRE(text_case("text_opaque", BG, false, 0) == 0);
    REQUIRE(text_case("text_cold", CONS32_GFX_TRANSPARENT, true, 0) == 0);
    REQUIRE(text_case("text_xor_opaque", BG, false, CONS32_GFX_XOR) == 0);
    REQUIRE(expand_case("expand_transparent", CONS32_GFX_TRANSPARENT) == 0);
    REQUIRE(expand_case("expand_opaque", BG) == 0);
    REQUIRE(queue_case("queue_transparent", FG | CONS32_BLIT_TRANSPARENT) == 0);
    REQUIRE(queue_case("queue_opaque", FG | BG << 8) == 0);
    REQUIRE(glyph_edges() == 0);
    REQUIRE(gfx_close() == CONS32_DEVICE_OK);
    return 0;
}

int32_t main(void)
{
    int32_t result = run();
    for (uint32_t i = 0; i < row_count; ++i) {
        Print("gt %s %u %u\n", rows[i].name, rows[i].edges, rows[i].extra);
    }
    Print("gt end\n");
    return result;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
