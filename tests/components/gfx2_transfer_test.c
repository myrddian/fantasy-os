/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

#include <string.h>

/* Transfer descriptors through COMMIT: the checks, the joint clip, the overlap rule and the
 * frame cost of LOAD, STORE, MOVE, COPY, KEY and FILL. The descriptor is slot 32 and the list is
 * the transfer, then END. */

#define COMMIT_RESULT 0x314
#define COMMIT_COST 0x318
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)
#define SIZE(width, height) ((uint32_t)(height) << 16 | (uint32_t)(width))
#define XY(x, y) ((uint32_t)(y) << 16 | (uint32_t)(x))

enum { ENCODING = 1, DESCRIPTOR = 5, TRANSFER = 7, COST = 8 };
enum { LOAD = 0x30, STORE, MOVE, COPY, KEY, FILL, EXPAND, LINE };
enum { VRAM_A = 1, VRAM_B, INPUT, MAP, OUTPUT, RASTER_FRONT, SCENE_FRONT, NARROW, UNSET };

typedef struct {
    uint32_t opcode, source, destination, src_xy, dst_xy, size, color, mode;
} Transfer;

static void put_surface(uint8_t *state, uint32_t slot, uint32_t base, uint32_t size,
                        uint32_t stride, uint32_t word3)
{
    gfx2_put_slot(state, slot, 0, base);
    gfx2_put_slot(state, slot, 1, size);
    gfx2_put_slot(state, slot, 2, stride);
    gfx2_put_slot(state, slot, 3, word3);
}

/* Both display pairs valid at the reset page addresses. */
static void put_frame(uint8_t *state)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_put_slot(state, 0, word, pages[word]);
    }
    gfx2_put_slot(state, 0, 4, SIZE(640, 480));
    gfx2_put_slot(state, 0, 5, 3);
}

/* Slots 1 and 2 are 64 x 64 VRAM surfaces, 3 to 5 the same in input TRAM, map RAM and output
 * buffer 0, 6 and 7 the front pages, and 8 slot 1's bytes with STRIDE 32. Slot 9 is not valid. */
static uint8_t *transfer_machine(void)
{
    uint8_t *state = gfx2_machine();
    put_frame(state);
    put_surface(state, VRAM_A, 0x00300000, SIZE(64, 64), 64, 0x80000003);
    put_surface(state, VRAM_B, 0x00310000, SIZE(64, 64), 64, 0x80000003);
    put_surface(state, INPUT, 0, SIZE(64, 64), 64, 0x80000013);
    put_surface(state, MAP, 0, SIZE(64, 64), 64, 0x80000023);
    put_surface(state, OUTPUT, 0, SIZE(64, 64), 64, 0x80000033);
    put_surface(state, RASTER_FRONT, 0, SIZE(640, 480), 640, 0x80003003);
    put_surface(state, SCENE_FRONT, 0, SIZE(640, 480), 640, 0x80004003);
    put_surface(state, NARROW, 0x00300000, SIZE(32, 64), 32, 0x80000003);
    put_surface(state, UNSET, 0x00320000, SIZE(64, 64), 64, 0x00000003);
    return state;
}

static void put_transfer(uint8_t *state, const Transfer *transfer)
{
    gfx2_put_slot(state, 32, 0, transfer->source);
    gfx2_put_slot(state, 32, 1, transfer->destination);
    gfx2_put_slot(state, 32, 2, transfer->src_xy);
    gfx2_put_slot(state, 32, 3, transfer->dst_xy);
    gfx2_put_slot(state, 32, 6, transfer->size);
    gfx2_put_slot(state, 32, 7, transfer->color);
    gfx2_put_slot(state, 32, 8, transfer->mode);
    gfx2_put_list(state, 0, transfer->opcode << 24 | 32);
}

static uint32_t result_of(const Transfer *transfer)
{
    uint8_t *state = transfer_machine();
    put_transfer(state, transfer);
    uint32_t result = gfx2_commit(state);
    free(state);
    return result;
}

/* COMMIT_COST of an accepted transfer. */
static uint32_t cost_of(const Transfer *transfer)
{
    uint8_t *state = transfer_machine();
    put_transfer(state, transfer);
    assert(gfx2_commit(state) == 0);
    uint32_t cost = gfx2_reg(state, COMMIT_COST);
    free(state);
    return cost;
}

/* 64 + 4,096, the transfer's 1 + 32 + 8 x 16 + 2 x 256, END, and 512 bytes at 8 an edge. */
static void copy_cost(void)
{
    Transfer copy = {COPY, VRAM_A, VRAM_B, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&copy) == 4898);
    /* An odd destination start adds a transfer to each row of an even width. */
    copy.dst_xy = XY(1, 0);
    assert(cost_of(&copy) == 4930);
    /* A logic mode reads the destination before it writes it, and doubles its bytes. */
    copy.dst_xy = 0;
    copy.mode = 1;
    assert(cost_of(&copy) == 5186);
    Transfer key = {KEY, VRAM_A, VRAM_B, 0, 0, SIZE(16, 16), 7, 0};
    assert(cost_of(&key) == 4898);
}

static void copy_clip(void)
{
    Transfer copy = {COPY, VRAM_A, VRAM_B, 0, XY(56, 60), SIZE(16, 16), 0, 0};
    assert(cost_of(&copy) == 4298);

    /* X of -8 retains columns 8-15: the cost of an 8 x 16 copy from column 8. */
    copy.dst_xy = 0x0000fff8;
    Transfer retained = {COPY, VRAM_A, VRAM_B, XY(8, 0), 0, SIZE(8, 16), 0, 0};
    assert(cost_of(&copy) == 4610 && cost_of(&retained) == 4610);

    /* Clipped to nothing: accepted, and the command alone costs 1. */
    copy.dst_xy = XY(64, 0);
    assert(cost_of(&copy) == 4162);
    copy.dst_xy = 0;
    copy.src_xy = XY(0, 64);
    assert(cost_of(&copy) == 4162);
    /* The source clips the rectangle too. */
    copy.src_xy = XY(56, 60);
    assert(cost_of(&copy) == 4298);
}

/* The fill_raster_back set: slot 1 is the whole raster back page, filled in the given mode. */
static uint8_t *raster_fill_machine(uint32_t mode)
{
    uint8_t *state = gfx2_machine();
    put_frame(state);
    put_surface(state, 1, 0, SIZE(640, 480), 640, 0x80001003);
    const Transfer fill = {FILL, 0, 1, 0, 0, SIZE(640, 480), 0x5a, mode};
    put_transfer(state, &fill);
    return state;
}

static void fill_raster_back(void)
{
    uint8_t *state = raster_fill_machine(0);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 353634);
    free(state);
}

static void tram_costs(void)
{
    const Transfer load = {LOAD, VRAM_A, INPUT, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&load) == 4866);
    const Transfer load_map = {LOAD, VRAM_A, MAP, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&load_map) == 4866);
    const Transfer store = {STORE, INPUT, VRAM_A, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&store) == 4866);
    const Transfer store_output = {STORE, OUTPUT, VRAM_A, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&store_output) == 4866);
    const Transfer move = {MOVE, INPUT, MAP, 0, 0, SIZE(16, 16), 0, 0};
    assert(cost_of(&move) == 4834);
}

static uint32_t code_of(uint32_t opcode, uint32_t source, uint32_t destination)
{
    const Transfer transfer = {opcode, source, destination, 0, 0, SIZE(16, 16), 0, 0};
    return result_of(&transfer);
}

static void transfer_space_codes(void)
{
    assert(code_of(LOAD, INPUT, MAP) == TRANSFER);
    assert(code_of(LOAD, VRAM_A, OUTPUT) == TRANSFER);
    assert(code_of(LOAD, VRAM_A, VRAM_B) == TRANSFER);
    assert(code_of(STORE, VRAM_A, VRAM_B) == TRANSFER);
    assert(code_of(STORE, INPUT, MAP) == TRANSFER);
    assert(code_of(MOVE, VRAM_A, MAP) == TRANSFER);
    assert(code_of(MOVE, INPUT, VRAM_A) == TRANSFER);
    assert(code_of(COPY, INPUT, VRAM_A) == TRANSFER);
    assert(code_of(COPY, VRAM_A, MAP) == TRANSFER);
    assert(code_of(KEY, MAP, VRAM_A) == TRANSFER);
    assert(code_of(KEY, VRAM_A, OUTPUT) == TRANSFER);
    assert(code_of(FILL, 0, INPUT) == TRANSFER);

    /* A front page is never a destination, but it is a source. */
    for (uint32_t front = RASTER_FRONT; front <= SCENE_FRONT; front++) {
        assert(code_of(COPY, VRAM_A, front) == TRANSFER);
        assert(code_of(KEY, VRAM_A, front) == TRANSFER);
        assert(code_of(FILL, 0, front) == TRANSFER);
        assert(code_of(STORE, INPUT, front) == TRANSFER);
        assert(code_of(LOAD, VRAM_A, front) == TRANSFER);
        assert(code_of(COPY, front, VRAM_A) == 0);
        assert(code_of(LOAD, front, INPUT) == 0);
    }
    assert(code_of(MOVE, INPUT, OUTPUT) == 0);
}

static void transfer_overlap(void)
{
    /* Intersecting intervals with unequal strides are refused in either direction. */
    assert(code_of(COPY, VRAM_A, NARROW) == TRANSFER);
    assert(code_of(COPY, NARROW, VRAM_A) == TRANSFER);
    assert(code_of(KEY, VRAM_A, NARROW) == TRANSFER);

    /* Equal strides are ordered as V1 orders them, so the transfer is accepted. */
    Transfer inside = {COPY, VRAM_A, VRAM_A, 0, XY(4, 4), SIZE(16, 16), 0, 0};
    assert(result_of(&inside) == 0);
    inside.opcode = MOVE;
    inside.source = inside.destination = INPUT;
    assert(result_of(&inside) == 0);

    /* The retained intervals decide: rows 32-47 of the narrow surface end below row 32 of slot 1. */
    Transfer apart = {COPY, NARROW, VRAM_A, XY(0, 32), XY(0, 32), SIZE(16, 16), 0, 0};
    assert(result_of(&apart) == 0);
    /* A rectangle clipped to nothing has no interval. */
    Transfer empty = {COPY, VRAM_A, NARROW, 0, XY(32, 0), SIZE(16, 16), 0, 0};
    assert(result_of(&empty) == 0);
    /* A fill has no source to overlap, whatever its destination offset. */
    const Transfer fill = {FILL, 0, VRAM_A, 0, 0, SIZE(16, 16), 0, 0};
    assert(result_of(&fill) == 0);
}

/* The result of the valid 16 x 16 COPY with one descriptor word or the header replaced. */
static uint32_t patched(uint32_t opcode, uint32_t word, uint32_t value, uint32_t header)
{
    uint8_t *state = transfer_machine();
    const Transfer base = {opcode, opcode == FILL ? 0 : VRAM_A, opcode == LOAD ? INPUT : VRAM_B,
                           0, 0, SIZE(16, 16), 0, 0};
    put_transfer(state, &base);
    if (word < 16) {
        gfx2_put_slot(state, 32, word, value);
    }
    if (header != 0) {
        gfx2_put_list(state, 0, header);
    }
    uint32_t result = gfx2_commit(state);
    free(state);
    return result;
}

static void transfer_descriptor_codes(void)
{
    assert(patched(COPY, 16, 0, 0) == 0 && patched(FILL, 16, 0, 0) == 0);
    assert(patched(LOAD, 16, 0, 0) == 0);

    assert(patched(COPY, 16, 0, 0x3300001f) == DESCRIPTOR);
    assert(patched(COPY, 0, 0, 0) == DESCRIPTOR);
    assert(patched(COPY, 0, 32, 0) == DESCRIPTOR);
    assert(patched(COPY, 1, UNSET, 0) == DESCRIPTOR);
    assert(patched(COPY, 1, 0, 0) == DESCRIPTOR);
    assert(patched(FILL, 0, VRAM_A, 0) == DESCRIPTOR);
    assert(patched(FILL, 2, 1, 0) == DESCRIPTOR);
    assert(patched(COPY, 7, 256, 0) == DESCRIPTOR);
    assert(patched(COPY, 8, 4, 0) == DESCRIPTOR);
    assert(patched(COPY, 8, 0x00020000, 0) == DESCRIPTOR);
    assert(patched(LOAD, 8, 1, 0) == DESCRIPTOR);
    assert(patched(COPY, 6, 0x00100000, 0) == DESCRIPTOR);
    assert(patched(COPY, 6, 0x00101001, 0) == DESCRIPTOR);
    assert(patched(COPY, 6, 0x00000010, 0) == DESCRIPTOR);
    assert(patched(COPY, 6, 0x10010010, 0) == DESCRIPTOR);
    assert(patched(COPY, 4, 1, 0) == DESCRIPTOR);
    assert(patched(COPY, 5, 1, 0) == DESCRIPTOR);
    assert(patched(COPY, 10, 1, 0) == DESCRIPTOR);
    assert(patched(COPY, 15, 0x80000000, 0) == DESCRIPTOR);
    assert(patched(COPY, 9, 1, 0) == DESCRIPTOR);
    assert(patched(FILL, 9, 1, 0) == DESCRIPTOR);

    /* Accepted edges of the same fields: the largest size, colour and mode. The background
     * bits of MODE are ignored outside EXPAND (ruling T6). */
    assert(patched(COPY, 6, 0x10001000, 0) == 0);
    assert(patched(COPY, 7, 255, 0) == 0);
    assert(patched(COPY, 8, 0x0001ff03, 0) == 0);
    assert(patched(LOAD, 8, 0x0001ff00, 0) == 0);

    /* A descriptor fault comes before a space fault. */
    assert(patched(COPY, 0, 0, 0) == DESCRIPTOR);
    uint8_t *state = transfer_machine();
    const Transfer both = {COPY, INPUT, VRAM_A, 0, 0, SIZE(16, 16), 256, 0};
    put_transfer(state, &both);
    assert(gfx2_commit(state) == DESCRIPTOR);
    free(state);
}

static void transfer_encoding_codes(void)
{
    assert(patched(COPY, 16, 0, 0x33010020) == ENCODING);
    assert(patched(COPY, 16, 0, 0x33000120) == ENCODING);
    assert(patched(COPY, 16, 0, 0x33008020) == ENCODING);
    /* IMM comes before the descriptor. */
    assert(patched(COPY, 16, 0, 0x3300011f) == ENCODING);
    /* EXPAND and LINE are not transfers yet. */
    assert(patched(COPY, 16, 0, 0x36000020) == ENCODING);
    assert(patched(COPY, 16, 0, 0x37000020) == ENCODING);
}

/* LOOP n, the XOR fill, ENDL, END: 1 + n x (618,273 + 1) + 1 edges and n x 614,400 bytes. */
static void transfer_cost_cap(void)
{
    uint8_t *state = raster_fill_machine(1);
    gfx2_put_list(state, 1, FILL << 24 | 32);
    gfx2_put_list(state, 0, 0x04000017);
    gfx2_put_list(state, 2, 0x05000000);
    assert(gfx2_commit(state) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 15990864);

    gfx2_put_list(state, 0, 0x04000018);
    assert(gfx2_commit(state) == RESULT(COST, 1));
    assert(gfx2_reg(state, COMMIT_COST) == 15990864);
    free(state);
}

/* Validation reads the set and the machine parameters only: neither front index nor any VRAM
 * byte changes COMMIT_RESULT or COMMIT_COST. */
static void validation_is_pure(void)
{
    for (uint32_t front = 0; front < 2; front++) {
        for (uint32_t fill = 0; fill < 2; fill++) {
            uint8_t *state = raster_fill_machine(0);
            gfx2_le_put(gfx2_gfx_word(state, 4), front);
            memset(gfx2_vram(state), fill ? 0xff : 0, GFX2_MIN_VRAM);
            assert(gfx2_commit(state) == 0);
            assert(gfx2_reg(state, COMMIT_COST) == 353634);
            free(state);

            /* A refusal is as blind: the fill aimed at the front page. */
            state = raster_fill_machine(0);
            gfx2_put_slot(state, 1, 3, 0x80003003);
            gfx2_le_put(gfx2_gfx_word(state, 4), front);
            memset(gfx2_vram(state), fill ? 0xff : 0, GFX2_MIN_VRAM);
            assert(gfx2_commit(state) == RESULT(TRANSFER, 0));
            assert(gfx2_reg(state, COMMIT_COST) == 0);
            free(state);
        }
    }
}

/* The frame's walk charges what the pre-pass charged, with either front index. */
static void transfer_frame_cost(void)
{
    for (uint32_t front = 0; front < 2; front++) {
        uint8_t *state = raster_fill_machine(1);
        gfx2_le_put(gfx2_gfx_word(state, 4), front);
        assert(gfx2_commit(state) == 0);
        uint32_t cost = gfx2_reg(state, COMMIT_COST);
        gfx2_run_frame(state);
        assert(gfx2_reg(state, 0x320) == 1 && gfx2_reg(state, 0x328) == cost);
        assert(cons32_devices_valid(state) == 1);
        free(state);
    }
}

void test_gfx2_transfer(void)
{
    copy_cost();
    copy_clip();
    fill_raster_back();
    tram_costs();
    transfer_space_codes();
    transfer_overlap();
    transfer_descriptor_codes();
    transfer_encoding_codes();
    transfer_cost_cap();
    validation_is_pure();
    transfer_frame_cost();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
