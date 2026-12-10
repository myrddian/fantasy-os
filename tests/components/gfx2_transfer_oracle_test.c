/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include <stdbool.h>
#include <string.h>

/* The V1 Blitter as the oracle of the V2 rectangle transfers. Each case runs on a V1 machine,
 * on raw scratch operands or onto the 1,024 x 768 draw page, and on a V2 machine whose VRAM
 * holds the same bytes under surfaces of the same geometry. The memories must end equal, and
 * V1's BLIT_EDGES must be the V2 command's cost less 1. */

#define V1_BLIT_STATUS UINT32_C(0xf005c0c0)
#define V1_BLIT_START UINT32_C(0xf005c0c4)
#define V1_BLIT_EDGES UINT32_C(0xf005c0c8)
#define V1_BLIT_SRC UINT32_C(0xf005c0d0)
#define V1_BLIT_SIZE UINT32_C(0xf005c0e8)
#define V1_BLIT_COLOR UINT32_C(0xf005c0ec)
#define V1_BLIT_MODE UINT32_C(0xf005c100)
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

/* A rectangle operation. A raw destination lies at dst in scratch with dst_stride. A page
 * destination is the draw page at (x, y). The source, unless a FILL, is raw at src. */
typedef struct {
    uint32_t opcode, width, height, src, src_stride, dst, dst_stride, color, mode;
    bool page;
    int32_t x, y;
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
    static const uint32_t start[] = {[COPY - COPY] = 1, [KEY - COPY] = 3, [FILL - COPY] = 2};
    const uint32_t words[6] = {
        V1_SCRATCH + c->src,
        c->page ? V1_FB_1024 : V1_SCRATCH + c->dst,
        0,
        c->page ? xy_word(c->x, c->y) : 0,
        c->src_stride,
        c->page ? 0 : c->dst_stride,
    };
    for (uint32_t word = 0; word < 6; word++) {
        v1_write(state, V1_BLIT_SRC + 4 * word, words[word]);
    }
    v1_write(state, V1_BLIT_SIZE, SIZE(c->width, c->height));
    v1_write(state, V1_BLIT_COLOR, c->color);
    v1_write(state, V1_BLIT_MODE, c->mode);
    v1_write(state, V1_BLIT_START, start[c->opcode - COPY]);
    uint32_t edges = v1_read(state, V1_BLIT_EDGES);
    assert(v1_read(state, V1_BLIT_STATUS) == (edges != 0));
    gfx2_ticks(state, edges);
    assert(v1_read(state, V1_BLIT_STATUS) == 0);
    return edges;
}

/* The bytes the destination retains: all of a raw rectangle, or its part inside the page. */
static uint32_t retained_bytes(const Case *c)
{
    if (!c->page) {
        return c->width * c->height;
    }
    int32_t left = c->x < 0 ? 0 : c->x;
    int32_t top = c->y < 0 ? 0 : c->y;
    int32_t right = c->x + (int32_t)c->width > PAGE_WIDTH ? PAGE_WIDTH : c->x + (int32_t)c->width;
    int32_t bottom =
        c->y + (int32_t)c->height > PAGE_HEIGHT ? PAGE_HEIGHT : c->y + (int32_t)c->height;
    return right > left && bottom > top ? (uint32_t)((right - left) * (bottom - top)) : 0;
}

/* Commits the case as slot 32 over surfaces 1 and 2, runs its frame, and returns the command's
 * cost c: COMMIT_COST less FRAME_BASE, L_FRAME, END and the memory term. */
static uint32_t v2_run(uint8_t *state, const Case *c)
{
    bool fill = c->opcode == FILL;
    put_frame(state);
    if (!fill) {
        put_surface(state, 1, V2_SCRATCH + c->src, SIZE(c->width, c->height), c->src_stride,
                    SURFACE_VRAM);
    }
    if (c->page) {
        put_surface(state, 2, V2_PAGE, SIZE(PAGE_WIDTH, PAGE_HEIGHT), PAGE_WIDTH, SURFACE_VRAM);
    } else {
        put_surface(state, 2, V2_SCRATCH + c->dst, SIZE(c->width, c->height), c->dst_stride,
                    SURFACE_VRAM);
    }
    const Transfer transfer = {
        c->opcode, fill ? 0 : 1, 2, 0, c->page ? xy_word(c->x, c->y) : 0,
        SIZE(c->width, c->height), c->color, c->mode,
    };
    put_transfer(state, &transfer);
    assert(gfx2_commit(state) == 0);
    uint32_t rectangle = retained_bytes(c);
    uint32_t bytes = (fill ? 0 : rectangle) + (c->mode != 0 ? 2 * rectangle : rectangle);
    uint32_t cost = gfx2_reg(state, COMMIT_COST) - 64 - 4096 - 1 - (bytes + 7) / 8;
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
    assert(changed == (retained_bytes(c) != 0));
    free(untouched);
    free(v1);
    free(v2);
}

static const Case raw_cases[] = {
    /* 33 x 7 with strides 37 and 41, as a copy and as a keyed copy. */
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 0, false, 0, 0},
    {KEY, 33, 7, 5, 37, 4000, 41, 7, 0, false, 0, 0},
    /* Overlapping at equal stride, the destination above the source and below it. */
    {COPY, 33, 7, 1000, 40, 1043, 40, 0, 0, false, 0, 0},
    {COPY, 33, 7, 1043, 40, 1000, 40, 0, 0, false, 0, 0},
    {COPY, 33, 7, 1000, 40, 1003, 40, 0, 0, false, 0, 0},
    {COPY, 33, 7, 1003, 40, 1000, 40, 0, 0, false, 0, 0},
    {KEY, 33, 7, 1000, 40, 1043, 40, 7, 0, false, 0, 0},
    {KEY, 33, 7, 1043, 40, 1000, 40, 7, 0, false, 0, 0},
    {COPY, 33, 7, 1000, 40, 1043, 40, 0, 1, false, 0, 0},
    {COPY, 33, 7, 1043, 40, 1000, 40, 0, 3, false, 0, 0},
    {KEY, 33, 7, 1000, 40, 1003, 40, 7, 2, false, 0, 0},
    /* Each logic mode, for a fill, a copy and a keyed copy. */
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 0, false, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 1, false, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 2, false, 0, 0},
    {FILL, 33, 7, 0, 0, 4000, 41, 0x0f, 3, false, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 1, false, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 2, false, 0, 0},
    {COPY, 33, 7, 5, 37, 4000, 41, 0, 3, false, 0, 0},
    {KEY, 33, 7, 5, 37, 4000, 41, 7, 1, false, 0, 0},
    /* Even widths with odd and even row starts, at odd and even strides. */
    {COPY, 16, 6, 4, 40, 4000, 48, 0, 0, false, 0, 0},
    {COPY, 16, 6, 5, 40, 4000, 48, 0, 0, false, 0, 0},
    {COPY, 16, 6, 4, 40, 4001, 48, 0, 0, false, 0, 0},
    {COPY, 16, 6, 5, 37, 4001, 41, 0, 0, false, 0, 0},
    {COPY, 16, 6, 4, 37, 4000, 41, 0, 0, false, 0, 0},
    {COPY, 16, 5, 5, 37, 4000, 41, 0, 2, false, 0, 0},
    {FILL, 16, 5, 0, 0, 4001, 41, 0x0f, 1, false, 0, 0},
    {FILL, 16, 6, 0, 0, 4000, 48, 0x0f, 0, false, 0, 0},
};

static const Case page_cases[] = {
    /* Unclipped, then clipped on the left, right, top and bottom, at a corner, and away. */
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 100, 100},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, -5, 10},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1010, 10},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, -3},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, 765},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, -6, -4},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1001, 764},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 1024, 10},
    {COPY, 33, 7, 5, 37, 0, 0, 0, 0, true, 10, -7},
    {KEY, 33, 7, 5, 37, 0, 0, 7, 1, true, -5, 765},
    {FILL, 34, 7, 0, 0, 0, 0, 0x0f, 0, true, -5, 10},
    {FILL, 34, 7, 0, 0, 0, 0, 0x0f, 3, true, 1007, 766},
    {COPY, 1024, 2, 0, 1024, 0, 0, 0, 0, true, 0, 766},
};

void test_gfx2_transfer_oracle(void)
{
    for (uint32_t index = 0; index < sizeof raw_cases / sizeof raw_cases[0]; index++) {
        oracle(&raw_cases[index]);
    }
    for (uint32_t index = 0; index < sizeof page_cases / sizeof page_cases[0]; index++) {
        oracle(&page_cases[index]);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
