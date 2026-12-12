/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include <string.h>

/* Transfers in the frame model: a frame's work is whole at its start, a refused list does
 * nothing, display roles resolve through the front indices, ONCE, and the ends of each memory. */

#define CONTROL 0x304
#define COMMIT_COST 0x318
#define FRAME_STARTED 0x320
#define FRAME_PUBLISHED 0x324
#define FRAME_COST 0x328
#define FRAME_REMAINING 0x32c
#define RUNNING 1u

#define BASE_A UINT32_C(0x00300000)
#define BASE_B UINT32_C(0x00310000)
#define PAGE1 UINT32_C(0x000C0000)
#define SCENE_PAGE0 UINT32_C(0x00180000)
#define SCENE_PAGE1 UINT32_C(0x001CB000)
#define MEMORY_BYTES (GFX2_MIN_BYTES - CONS32_DEVICE_V2_BASE_BYTES)

enum { SURFACE_A = 1, SURFACE_B, INPUT, RASTER_BACK, SCENE_BACK, RASTER_FRONT, SCENE_FRONT };

/* Slots 1 and 2 are 64 x 64 VRAM surfaces, A filled with A5, and 3 the same shape in input TRAM.
 * Slots 4 to 7 are 64 x 64 at the top of the raster and scene back and front pages, for each
 * pair the flags make valid. */
static uint8_t *frame_machine(uint32_t flags)
{
    uint8_t *state = gfx2_machine();
    put_frame_flags(state, flags);
    put_surface(state, SURFACE_A, BASE_A, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, SURFACE_B, BASE_B, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, INPUT, 0, SIZE(64, 64), 64, SURFACE_INPUT);
    for (uint32_t role = 1; role <= 4; role++) {
        /* A role of a pair that is not valid would be refused (ruling T2). */
        if (!((flags >> ((role - 1) & 1)) & 1)) {
            continue;
        }
        put_surface(state, RASTER_BACK + role - 1, 0, SIZE(64, 64), 64, SURFACE_ROLE(role));
    }
    memset(gfx2_vram(state) + BASE_A, 0xa5, 4096);
    return state;
}

/* All of TRAM and VRAM. */
static uint8_t *memory_copy(uint8_t *state)
{
    uint8_t *copy = malloc(MEMORY_BYTES);
    assert(copy != NULL);
    memcpy(copy, gfx2_tram_input(state), MEMORY_BYTES);
    return copy;
}

static void frame_is_atomic(void)
{
    uint8_t *state = frame_machine(3);
    const Transfer copy = {COPY, SURFACE_A, SURFACE_B, 0, 0, SIZE(64, 64), 0, 0};
    const Transfer load = {LOAD, SURFACE_A, INPUT, 0, 0, SIZE(64, 64), 0, 0};
    put_transfer_at(state, 0, 32, &copy);
    put_transfer_at(state, 1, 33, &load);
    assert(gfx2_commit(state) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);

    /* COMMIT and the edges before the vertical blank move nothing. */
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 2) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state) - 1);
    assert(gfx2_vram(state)[BASE_B] == 0 && gfx2_tram_input(state)[0] == 0);

    /* The tick of the starting vertical blank does the whole frame, C edges before COMPLETE. */
    gfx2_ticks(state, 1);
    assert(memcmp(gfx2_vram(state) + BASE_B, gfx2_vram(state) + BASE_A, 4096) == 0);
    assert(memcmp(gfx2_tram_input(state), gfx2_vram(state) + BASE_A, 4096) == 0);
    assert(gfx2_vram(state)[BASE_B + 4095] == 0xa5);
    assert(gfx2_frame_state(state) == RUNNING);
    assert(gfx2_reg(state, FRAME_COST) == cost && gfx2_reg(state, FRAME_REMAINING) == cost);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

/* A list refused at COMMIT changes no byte of VRAM or TRAM, though its first commands are valid
 * transfers. */
static void refused_list_does_nothing(void)
{
    uint8_t *state = frame_machine(3);
    const Transfer copy = {COPY, SURFACE_A, SURFACE_B, 0, 0, SIZE(64, 64), 0, 0};
    const Transfer load = {LOAD, SURFACE_A, INPUT, 0, 0, SIZE(64, 64), 0, 0};
    const Transfer front = {FILL, 0, RASTER_FRONT, 0, 0, SIZE(64, 64), 0x11, 0};
    put_transfer_at(state, 0, 32, &copy);
    put_transfer_at(state, 1, 33, &load);
    put_transfer_at(state, 2, 34, &front);
    uint8_t *before = memory_copy(state);
    assert(gfx2_commit(state) == (7u | 2u << 16));
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 0) == CONS32_BUS_READY);
    /* Frames of the reset active set start meanwhile. The refused set is never one of them. */
    gfx2_ticks(state, 2 * GFX2_VBLANK_EDGES);
    assert(gfx2_reg(state, FRAME_STARTED) == 2 && gfx2_reg(state, 0x31c) == 0);
    assert(memcmp(gfx2_tram_input(state), before, MEMORY_BYTES) == 0);
    free(before);
    gfx2_free(state);
}

static uint8_t composed_red(const uint8_t *state, uint8_t *rgb)
{
    uint32_t width = 0;
    uint32_t height = 0;
    assert(cons32_video_compose(state, rgb, 3 * 1024 * 768, &width, &height) == 1);
    return rgb[0];
}

/* The raster pair is valid with its flip bit. The reset front index is 0, so the back page is
 * page 1 for the first frame and page 0 for the second. */
static void back_page_and_flip(void)
{
    uint8_t *state = frame_machine(0x11);
    uint8_t *vram = gfx2_vram(state);
    uint8_t *rgb = malloc(3 * 1024 * 768);
    assert(rgb != NULL);
    const Transfer fill = {FILL, 0, RASTER_BACK, 0, 0, SIZE(64, 64), 0xff, 0};
    put_transfer(state, &fill);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(vram[PAGE1] == 0xff && vram[PAGE1 + 63 * 64 + 63] == 0xff && vram[PAGE1 + 64 * 64] == 0);
    assert(vram[0] == 0 && vram[63 * 64 + 63] == 0);
    assert(gfx2_le(gfx2_gfx_word(state, 4)) == 0);
    uint8_t unfilled = composed_red(state, rgb);

    /* Publication flips, and the restarted list fills the new back page, page 0. */
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_PUBLISHED) == 1 && gfx2_reg(state, FRAME_STARTED) == 2);
    assert(gfx2_le(gfx2_gfx_word(state, 4)) == 1);
    assert(composed_red(state, rgb) == 255 && unfilled != 255);
    assert(vram[0] == 0xff && vram[63 * 64 + 63] == 0xff);
    assert(cons32_devices_valid(state) == 1);
    free(rgb);
    gfx2_free(state);
}

/* gfx2_surface_memory for each role and either front index: a back role is page 1 - front and a
 * front role page front, of its own pair. The front pages are read as COPY sources. */
static void roles_resolve_by_front_index(void)
{
    static const uint32_t pages[2][2] = {{0, PAGE1}, {SCENE_PAGE0, SCENE_PAGE1}};
    for (uint32_t fronts = 0; fronts < 4; fronts++) {
        uint8_t *state = frame_machine(3);
        uint8_t *vram = gfx2_vram(state);
        gfx2_le_put(gfx2_gfx_word(state, 4), fronts & 1);
        gfx2_le_put(gfx2_gfx_word(state, 5), fronts >> 1);
        for (uint32_t pair = 0; pair < 2; pair++) {
            vram[pages[pair][0]] = (uint8_t)(0x10 + pair);
            vram[pages[pair][1]] = (uint8_t)(0x20 + pair);
        }
        const Transfer raster = {COPY, RASTER_FRONT, SURFACE_A, 0, 0, SIZE(1, 1), 0, 0};
        const Transfer scene = {COPY, SCENE_FRONT, SURFACE_B, 0, 0, SIZE(1, 1), 0, 0};
        const Transfer raster_fill = {FILL, 0, RASTER_BACK, 0, XY(1, 0), SIZE(1, 1), 0x77, 0};
        const Transfer scene_fill = {FILL, 0, SCENE_BACK, 0, XY(1, 0), SIZE(1, 1), 0x78, 0};
        put_transfer_at(state, 0, 32, &raster);
        put_transfer_at(state, 1, 33, &scene);
        put_transfer_at(state, 2, 34, &raster_fill);
        put_transfer_at(state, 3, 35, &scene_fill);
        assert(gfx2_commit(state) == 0);
        gfx2_run_frame(state);
        assert(gfx2_reg(state, FRAME_STARTED) == 1);

        uint32_t raster_front = fronts & 1;
        uint32_t scene_front = fronts >> 1;
        assert(vram[BASE_A] == (raster_front ? 0x20 : 0x10));
        assert(vram[BASE_B] == (scene_front ? 0x21 : 0x11));
        assert(vram[pages[0][1 - raster_front] + 1] == 0x77);
        assert(vram[pages[0][raster_front] + 1] == 0);
        assert(vram[pages[1][1 - scene_front] + 1] == 0x78);
        assert(vram[pages[1][scene_front] + 1] == 0);
        gfx2_free(state);
    }
}

static void once_runs_once(void)
{
    const Transfer fill = {FILL, 0, SURFACE_A, 0, 0, SIZE(64, 64), 0x0f, 1};

    /* Under ONCE the XOR is applied once, however many vertical blanks pass. */
    uint8_t *state = frame_machine(3);
    put_transfer(state, &fill);
    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    gfx2_ticks(state, 3 * GFX2_VBLANK_EDGES);
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_reg(state, FRAME_PUBLISHED) == 1);
    assert(gfx2_vram(state)[BASE_A] == 0xaa && gfx2_vram(state)[BASE_A + 4095] == 0xaa);
    gfx2_free(state);

    /* With ONCE clear the list restarts: two frame starts restore the bytes. */
    state = frame_machine(3);
    put_transfer(state, &fill);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_write(state, GFX2_PAGE + CONTROL, 0) == CONS32_BUS_READY);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_STARTED) == 1 && gfx2_vram(state)[BASE_A] == 0xaa);
    gfx2_ticks(state, gfx2_edges_to_vblank(state));
    assert(gfx2_reg(state, FRAME_STARTED) == 2);
    assert(gfx2_vram(state)[BASE_A] == 0xa5 && gfx2_vram(state)[BASE_A + 4095] == 0xa5);
    gfx2_free(state);
}

/* Writes a 16 x 16 block of 64-byte rows that ends on the last byte of a space of the size. */
static void put_last_block(uint8_t *space, uint32_t bytes, uint32_t first, uint8_t rest)
{
    for (uint32_t row = 0; row < 16; row++) {
        uint8_t *bytes_row = space + bytes - 4096 + 64 * (48 + row) + 48;
        memset(bytes_row, rest, 16);
        bytes_row[0] = (uint8_t)first;
    }
}

/* Surfaces whose last byte is the last byte of VRAM and of each TRAM space, on a minimum-size
 * machine, where VRAM ends the device array. Every rectangle ends on that byte: a COPY in VRAM,
 * a LOAD to input TRAM, and a MOVE into map RAM, each output buffer and back to input TRAM, the
 * last from one column left so that it shows. Under ASan this proves no access leaves the array,
 * and the whole-memory comparison that none leaves its space. */
static void edge_of_memory(void)
{
    enum { VRAM_END = 1, VRAM_SOURCE, INPUT_END, MAP_END, OUTPUT0_END, OUTPUT1_END };
    uint8_t *state = gfx2_machine();
    put_frame(state);
    put_surface(state, VRAM_END, GFX2_MIN_VRAM - 4096, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, VRAM_SOURCE, BASE_A, SIZE(64, 64), 64, SURFACE_VRAM);
    put_surface(state, INPUT_END, GFX2_MIN_INPUT - 4096, SIZE(64, 64), 64, SURFACE_INPUT);
    put_surface(state, MAP_END, GFX2_MIN_MAP - 4096, SIZE(64, 64), 64, SURFACE_MAP);
    put_surface(state, OUTPUT0_END, GFX2_MIN_OUTPUT - 4096, SIZE(64, 64), 64, SURFACE_OUTPUT0);
    put_surface(state, OUTPUT1_END, GFX2_MIN_OUTPUT - 4096, SIZE(64, 64), 64, SURFACE_OUTPUT1);
    memset(gfx2_vram(state) + BASE_A, 0xa5, 4096);

    const Transfer copy = {COPY, VRAM_SOURCE, VRAM_END, 0, XY(48, 48), SIZE(16, 16), 0, 0};
    const Transfer load = {LOAD, VRAM_SOURCE, INPUT_END, 0, XY(48, 48), SIZE(16, 16), 0, 0};
    put_transfer_at(state, 0, 32, &copy);
    put_transfer_at(state, 1, 33, &load);
    for (uint32_t hop = 0; hop < 3; hop++) {
        const Transfer move = {MOVE, INPUT_END + hop, MAP_END + hop, XY(48, 48), XY(48, 48),
                               SIZE(16, 16), 0, 0};
        put_transfer_at(state, 2 + hop, 34 + hop, &move);
    }
    const Transfer back = {MOVE, OUTPUT1_END, INPUT_END, XY(47, 48), XY(48, 48), SIZE(16, 16),
                           0, 0};
    put_transfer_at(state, 5, 37, &back);

    uint8_t *expected = memory_copy(state);
    uint8_t *map = expected + GFX2_MIN_INPUT;
    uint8_t *output = map + GFX2_MIN_MAP;
    put_last_block(expected, GFX2_MIN_INPUT, 0, 0xa5);
    put_last_block(map, GFX2_MIN_MAP, 0xa5, 0xa5);
    put_last_block(output, GFX2_MIN_OUTPUT, 0xa5, 0xa5);
    put_last_block(output + GFX2_MIN_OUTPUT, GFX2_MIN_OUTPUT, 0xa5, 0xa5);
    put_last_block(output + 2 * GFX2_MIN_OUTPUT, GFX2_MIN_VRAM, 0xa5, 0xa5);

    assert(gfx2_commit(state) == 0);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_STARTED) == 1);
    assert(gfx2_vram(state)[GFX2_MIN_VRAM - 1] == 0xa5 && state[GFX2_MIN_BYTES - 1] == 0xa5);
    assert(gfx2_tram_input(state)[GFX2_MIN_INPUT - 1] == 0xa5);
    assert(gfx2_tram_input(state)[GFX2_MIN_INPUT - 16] == 0);
    assert(gfx2_tram_map(state)[GFX2_MIN_MAP - 1] == 0xa5);
    assert(gfx2_tram_output(state, 0)[GFX2_MIN_OUTPUT - 1] == 0xa5);
    assert(gfx2_tram_output(state, 1)[GFX2_MIN_OUTPUT - 1] == 0xa5);
    assert(memcmp(gfx2_tram_input(state), expected, MEMORY_BYTES) == 0);
    assert(cons32_devices_valid(state) == 1);
    free(expected);
    gfx2_free(state);
}

void test_gfx2_transfer_frame(void)
{
    frame_is_atomic();
    refused_list_does_nothing();
    back_page_and_flip();
    roles_resolve_by_front_index();
    once_runs_once();
    edge_of_memory();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
