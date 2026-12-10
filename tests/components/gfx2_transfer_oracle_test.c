/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include <stdbool.h>
#include <string.h>

/* The V1 Blitter as the oracle of the V2 transfers. Each case runs on a V1 machine, on raw
 * scratch operands or onto the 1,024 x 768 draw page, and on a V2 machine whose VRAM holds the
 * same bytes under surfaces of the same geometry. The memories must end equal, and V1's
 * BLIT_EDGES must be the V2 command's cost less 1. */

#define V1_BLIT_STATUS UINT32_C(0xf005c0c0)
#define V1_BLIT_START UINT32_C(0xf005c0c4)
#define V1_BLIT_EDGES UINT32_C(0xf005c0c8)
#define V1_BLIT_SRC UINT32_C(0xf005c0d0)
#define V1_BLIT_SIZE UINT32_C(0xf005c0e8)
#define V1_BLIT_COLOR UINT32_C(0xf005c0ec)
#define V1_BLIT_MODE UINT32_C(0xf005c100)
#define V1_BLIT_END_XY UINT32_C(0xf005c104)
#define V1_BUFFER_CONTROL UINT32_C(0xf005c0a4)
#define V1_FB_1024 UINT32_C(0xf0100000)
#define V1_SCRATCH UINT32_C(0xf0260000)

#define SCRATCH_BYTES UINT32_C(262144)
#define PAGE_WIDTH 1024
#define PAGE_HEIGHT 768
#define PAGE_BYTES UINT32_C(786432)
/* Where the V2 machine keeps its copies of V1's scratch and draw page, clear of the pages. */
#define V2_SCRATCH UINT32_C(0x00300000)
#define V2_PAGE UINT32_C(0x00400000)
#define COMMIT_COST 0x318
#define END_XY_WORD 9
#define SURFACE_BITS UINT32_C(0x80000000) /* Format 0, 1 bpp, in VRAM. */
#define BACKGROUND(value) ((uint32_t)(value) << 8)
#define TRANSPARENT UINT32_C(0x10000)

/* An operation. A raw destination lies at dst in scratch with dst_stride. A page destination is
 * the draw page at (x, y). The source, unless a FILL or LINE, is raw at src; an EXPAND source
 * is 1 bpp, width pixels a row. A LINE runs from (x, y) to (end_x, end_y) in the draw page or in
 * a raw width x height extent, and drawn is its pixels inside the extent. mode is BLIT_MODE. */
typedef struct {
    uint32_t opcode, width, height, src, src_stride, dst, dst_stride, color, mode;
    bool page;
    int32_t x, y;
    int32_t end_x, end_y;
    uint32_t drawn;
} Case;

static uint8_t pattern(uint32_t index, uint32_t seed)
{
    uint32_t hash = (index + seed) * 2654435761u;
    return ((hash >> 12) & 3u) == 0 ? 7 : (uint8_t)(hash >> 24);
}

static void fill_pattern(uint8_t *scratch, uint8_t *page)
{
    for (uint32_t index = 0; index < SCRATCH_BYTES; index++) {
        scratch[index] = pattern(index, 1);
    }
    for (uint32_t index = 0; index < PAGE_BYTES; index++) {
        page[index] = pattern(index, 77777);
    }
}

static void v1_write(uint8_t *state, uint32_t address, uint32_t value)
{
    uint64_t reply = address < CONS32_GFX_BASE
                         ? cons32_devices_bus(state, CONS32_BUS_WRITE, address, value, 15)
                         : cons32_video_bus(state, CONS32_BUS_WRITE, address, value, 15, 1);
    assert(reply == CONS32_BUS_READY);
}

static uint32_t v1_read(uint8_t *state, uint32_t address)
{
    uint64_t reply = cons32_devices_bus(state, CONS32_BUS_READ, address, 0, 15);
    assert((reply & ~UINT64_C(0xffffffff)) == CONS32_BUS_READY);
    return (uint32_t)reply;
}

static uint32_t xy_word(int32_t x, int32_t y)
{
    return ((uint32_t)y & 0xffffu) << 16 | ((uint32_t)x & 0xffffu);
}

/* A V1 machine with a buffered 1,024 x 768 raster, whose draw page is page 1. */
static uint8_t *v1_machine(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    v1_write(state, V1_BUFFER_CONTROL, 2);
    gfx2_ticks(state, GFX2_VBLANK_EDGES);
    v1_write(state, V1_FB_1024 + 8, 0x5a);
    assert(state[CONS32_RASTER_1024_PAGE1_OFFSET + 8] == 0x5a);
    return state;
}

/* Runs the case on the V1 Blitter to retirement and returns its BLIT_EDGES. */
static uint32_t v1_run(uint8_t *state, const Case *c)
{
    static const uint32_t start[] = {
        [COPY - COPY] = 1, [KEY - COPY] = 3, [FILL - COPY] = 2, [EXPAND - COPY] = 4,
        [LINE - COPY] = 5,
    };
    const uint32_t words[6] = {
        V1_SCRATCH + c->src,
        c->page ? V1_FB_1024 : V1_SCRATCH + c->dst,
        0,
        c->page || c->opcode == LINE ? xy_word(c->x, c->y) : 0,
        c->src_stride,
        c->page ? 0 : c->dst_stride,
    };
    for (uint32_t word = 0; word < 6; word++) {
        v1_write(state, V1_BLIT_SRC + 4 * word, words[word]);
    }
    v1_write(state, V1_BLIT_SIZE, SIZE(c->width, c->height));
    v1_write(state, V1_BLIT_COLOR, c->color);
    v1_write(state, V1_BLIT_MODE, c->mode);
    v1_write(state, V1_BLIT_END_XY, xy_word(c->end_x, c->end_y));
    v1_write(state, V1_BLIT_START, start[c->opcode - COPY]);
    uint32_t edges = v1_read(state, V1_BLIT_EDGES);
    assert(v1_read(state, V1_BLIT_STATUS) == (edges != 0));
    gfx2_ticks(state, edges);
    assert(v1_read(state, V1_BLIT_STATUS) == 0);
    return edges;
}

/* The rectangle the destination retains: all of a raw one, or its part inside the page. */
static void retained(const Case *c, uint32_t *width, uint32_t *height)
{
    *width = *height = 0;
    if (!c->page) {
        *width = c->width;
        *height = c->height;
        return;
    }
    int32_t left = c->x < 0 ? 0 : c->x;
    int32_t top = c->y < 0 ? 0 : c->y;
    int32_t right = c->x + (int32_t)c->width > PAGE_WIDTH ? PAGE_WIDTH : c->x + (int32_t)c->width;
    int32_t bottom =
        c->y + (int32_t)c->height > PAGE_HEIGHT ? PAGE_HEIGHT : c->y + (int32_t)c->height;
    if (right > left && bottom > top) {
        *width = (uint32_t)(right - left);
        *height = (uint32_t)(bottom - top);
    }
}

/* The bytes the operation writes: its retained rectangle, or the pixels a line draws. */
static uint32_t written_bytes(const Case *c)
{
    if (c->opcode == LINE) {
        return c->drawn;
    }
    uint32_t width, height;
    retained(c, &width, &height);
    return width * height;
}

/* The memory term's bytes, the destination doubled in a logic mode. EXPAND reads the bytes that
 * hold its retained bits, from the bit the page's left edge clips to. */
static uint32_t memory_bytes(const Case *c)
{
    uint32_t written = written_bytes(c);
    uint32_t bytes = (c->mode & 3) != 0 ? 2 * written : written;
    uint32_t width, height;
    retained(c, &width, &height);
    if (c->opcode == EXPAND && width != 0) {
        uint32_t shift = c->page && c->x < 0 ? (uint32_t)-c->x & 7u : 0;
        bytes += (shift + width + 7) / 8 * height;
    } else if (c->opcode == COPY || c->opcode == KEY) {
        bytes += written;
    }
    return bytes;
}

static void put_source(uint8_t *state, const Case *c)
{
    if (c->opcode == FILL || c->opcode == LINE) {
        return;
    }
    put_surface(state, 1, V2_SCRATCH + c->src, SIZE(c->width, c->height), c->src_stride,
                c->opcode == EXPAND ? SURFACE_BITS : SURFACE_VRAM);
}

/* Commits the case as slot 32 over surfaces 1 and 2, runs its frame, and returns the command's
 * cost c: COMMIT_COST less FRAME_BASE, L_FRAME, END and the memory term. */
static uint32_t v2_run(uint8_t *state, const Case *c)
{
    bool line = c->opcode == LINE;
    put_frame(state);
    put_source(state, c);
    if (c->page) {
        put_surface(state, 2, V2_PAGE, SIZE(PAGE_WIDTH, PAGE_HEIGHT), PAGE_WIDTH, SURFACE_VRAM);
    } else {
        put_surface(state, 2, V2_SCRATCH + c->dst, SIZE(c->width, c->height), c->dst_stride,
                    SURFACE_VRAM);
    }
    const Transfer transfer = {
        c->opcode, c->opcode == FILL || line ? 0 : 1, 2, 0,
        c->page || line ? xy_word(c->x, c->y) : 0, line ? 0 : SIZE(c->width, c->height),
        c->color, c->mode,
    };
    put_transfer(state, &transfer);
    if (line) {
        gfx2_put_slot(state, 32, END_XY_WORD, xy_word(c->end_x, c->end_y));
    }
    assert(gfx2_commit(state) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST) - 64 - 4096 - 1 - (memory_bytes(c) + 7) / 8;
    gfx2_run_frame(state);
    assert(gfx2_reg(state, 0x320) == 1 && gfx2_reg(state, 0x328) == gfx2_reg(state, COMMIT_COST));
    return cost;
}

static void oracle(const Case *c)
{
    uint8_t *v1 = v1_machine();
    uint8_t *v2 = gfx2_machine();
    uint8_t *v1_scratch = v1 + CONS32_BLIT_SCRATCH_OFFSET;
    uint8_t *v1_page = v1 + CONS32_RASTER_1024_PAGE1_OFFSET;
    uint8_t *v2_scratch = gfx2_vram(v2) + V2_SCRATCH;
    uint8_t *v2_page = gfx2_vram(v2) + V2_PAGE;
    fill_pattern(v1_scratch, v1_page);
    fill_pattern(v2_scratch, v2_page);

    uint32_t edges = v1_run(v1, c);
    uint32_t cost = v2_run(v2, c);
    assert(cost == edges + 1);
    assert(memcmp(v1_scratch, v2_scratch, SCRATCH_BYTES) == 0);
    assert(memcmp(v1_page, v2_page, PAGE_BYTES) == 0);

    /* Neither run was a no-op, unless the rectangle is clipped away. */
    uint8_t *untouched = malloc(SCRATCH_BYTES + PAGE_BYTES);
    assert(untouched != NULL);
    fill_pattern(untouched, untouched + SCRATCH_BYTES);
    bool changed = memcmp(untouched, v2_scratch, SCRATCH_BYTES) != 0 ||
                   memcmp(untouched + SCRATCH_BYTES, v2_page, PAGE_BYTES) != 0;
    assert(changed == (written_bytes(c) != 0));
    free(untouched);
    free(v1);
    free(v2);
}

static const Case raw_cases[] = {
    /* 33 x 7 with strides 37 and 41, as a copy and as a keyed copy. */
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 0, false, 0, 0, 0, 0, 0},
    {KEY, 33, 7, 5, 37, 4000, 41, 7, 0, false, 0, 0, 0, 0, 0},
    /* Overlapping at equal stride, the destination above the source and below it. */
    {COPY, 33, 7, 1000, 40, 1043, 40, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 1043, 40, 1000, 40, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 1000, 40, 1003, 40, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 1003, 40, 1000, 40, 0, 0, false, 0, 0, 0, 0, 0},
    {KEY, 33, 7, 1000, 40, 1043, 40, 7, 0, false, 0, 0, 0, 0, 0},
    {KEY, 33, 7, 1043, 40, 1000, 40, 7, 0, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 1000, 40, 1043, 40, 0, 1, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 1043, 40, 1000, 40, 0, 3, false, 0, 0, 0, 0, 0},
    {KEY, 33, 7, 1000, 40, 1003, 40, 7, 2, false, 0, 0, 0, 0, 0},
    /* Each logic mode, for a fill, a copy and a keyed copy. */
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 0, false, 0, 0, 0, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 1, false, 0, 0, 0, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 2, false, 0, 0, 0, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 3, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 1, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 2, false, 0, 0, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 3, false, 0, 0, 0, 0, 0},
    {KEY, 33, 7, 5, 37, 4000, 41, 7, 1, false, 0, 0, 0, 0, 0},
    /* Even widths with odd and even row starts, at odd and even strides. */
    {COPY, 16, 6, 4, 40, 4000, 48, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 16, 6, 5, 40, 4000, 48, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 16, 6, 4, 40, 4001, 48, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 16, 6, 5, 37, 4001, 41, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 16, 6, 4, 37, 4000, 41, 0, 0, false, 0, 0, 0, 0, 0},
    {COPY, 16, 5, 5, 37, 4000, 41, 0, 2, false, 0, 0, 0, 0, 0},
    {FILL, 16, 5, 0, 0, 4001, 41, 0x0f, 1, false, 0, 0, 0, 0, 0},
    {FILL, 16, 6, 0, 0, 4000, 48, 0x0f, 0, false, 0, 0, 0, 0, 0},
};

static const Case page_cases[] = {
    /* Unclipped, then clipped on the left, right, top and bottom, at a corner, and away. */
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 100, 100, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, -5, 10, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1010, 10, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, -3, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, 765, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, -6, -4, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1001, 764, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1024, 10, 0, 0, 0},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, -7, 0, 0, 0},
    {KEY, 33, 7, 5, 37, 0, 0, 7, 1, true, -5, 765, 0, 0, 0},
    {FILL, 34, 7, 0, 0, 0, 0, 0x0f, 0, true, -5, 10, 0, 0, 0},
    {FILL, 34, 7, 0, 0, 0, 0, 0x0f, 3, true, 1007, 766, 0, 0, 0},
    {COPY, 1024, 2, 0, 1024, 0, 0, 0, 0, true, 0, 766, 0, 0, 0},
};

static const Case expand_line_cases[] = {
    /* Expands: raw, shifted by the page's left edge by 3 and by 11, and transparent in XOR. */
    {EXPAND, 33, 7, 5, 9, 4000, 41, 0x0f, BACKGROUND(0x21), false, 0, 0, 0, 0, 0},
    {EXPAND, 33, 7, 5, 9, 0, 0, 0x0f, BACKGROUND(0x21), true, -3, 10, 0, 0, 0},
    {EXPAND, 33, 7, 5, 9, 0, 0, 0x0f, BACKGROUND(0x21), true, -11, 10, 0, 0, 0},
    {EXPAND, 33, 7, 5, 9, 4000, 41, 0x0f, 1 | TRANSPARENT, false, 0, 0, 0, 0, 0},
    {EXPAND, 33, 7, 5, 9, 0, 0, 0x0f, 1 | TRANSPARENT, true, -5, 765, 0, 0, 0},
    /* Lines in raw extents: steep, steep in XOR, shallow and its reverse, and leaving. */
    {LINE, 16, 30, 0, 0, 4000, 41, 0x0f, 0, false, 2, 1, 5, 20, 20},
    {LINE, 16, 30, 0, 0, 4000, 41, 0x0f, 1, false, 2, 1, 5, 20, 20},
    {LINE, 40, 12, 0, 0, 4000, 41, 0x0f, 0, false, 1, 2, 30, 9, 30},
    {LINE, 40, 12, 0, 0, 4000, 41, 0x0f, 0, false, 30, 9, 1, 2, 30},
    {LINE, 16, 12, 0, 0, 4000, 41, 0x0f, 0, false, -3, 2, 20, 8, 16},
    {LINE, 16, 12, 0, 0, 4000, 41, 0x0f, 3, false, 5, -4, -6, 7, 2},
    /* A line on the draw page that leaves it at the corner. */
    {LINE, 0, 0, 0, 0, 0, 0, 0x0f, 0, true, 1000, 760, 1030, 770, 23},
};

void test_gfx2_transfer_oracle(void)
{
    for (uint32_t index = 0; index < sizeof raw_cases / sizeof raw_cases[0]; index++) {
        oracle(&raw_cases[index]);
    }
    for (uint32_t index = 0; index < sizeof page_cases / sizeof page_cases[0]; index++) {
        oracle(&page_cases[index]);
    }
    for (uint32_t index = 0; index < sizeof expand_line_cases / sizeof expand_line_cases[0];
         index++) {
        oracle(&expand_line_cases[index]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
