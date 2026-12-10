/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_transfer_test.h"

#include "../../hardware/devices/gfx2_cp.h"

#include <string.h>

/* BANDS, ENDB and band replay (command-list ISA v1, §Dispatch, §Band replay; rulings D1-D3).
 * Slot 1 is the band target: a VRAM surface 16 x 8 at 00300000 unless a test replaces it. */

#define COMMIT_COST 0x318
#define FRAME_COST 0x328
#define RESULT(code, index) ((uint32_t)(code) | (uint32_t)(index) << 16)
#define BASE UINT32_C(0x00300000)
#define SCENE_PAGE0 UINT32_C(0x00180000)
#define SCENE_PAGE1 UINT32_C(0x001CB000)
#define SCENE_BYTES UINT32_C(307200)
#define MEMORY_BYTES (GFX2_MIN_BYTES - CONS32_DEVICE_V2_BASE_BYTES)

#define BANDS UINT32_C(0x22010001)
#define ENDB UINT32_C(0x23000000)
#define FENCE UINT32_C(0x40000000)
#define UNI0 UINT32_C(0x12010000)
#define LOOP2 UINT32_C(0x04000002)
#define ENDL UINT32_C(0x05000000)
#define SKIPZ UINT32_C(0x06000020)

enum { ENCODING = 1, NESTING = 3, CAP, DESCRIPTOR, BOUNDS, TRANSFER };

static const uint32_t one_band[] = {BANDS, 8, ENDB, 0};
static const uint32_t three_bands[] = {BANDS, 3, ENDB, 0};

static uint8_t *band_machine(void)
{
    uint8_t *state = gfx2_machine();
    put_surface(state, 1, BASE, SIZE(16, 8), 16, SURFACE_VRAM);
    return state;
}

/* The scene pair valid at the reset pages, and slot 1 the whole scene back page. */
static uint8_t *scene_machine(void)
{
    uint8_t *state = gfx2_machine();
    put_frame_flags(state, 2);
    put_surface(state, 1, 0, SIZE(640, 480), 640, SURFACE_ROLE(2));
    return state;
}

static uint32_t commit_list(uint8_t *state, const uint32_t *list, uint32_t words)
{
    for (uint32_t i = 0; i < words; i++) {
        gfx2_put_list(state, i, list[i]);
    }
    return gfx2_commit(state);
}

/* Commits the list on the band machine and frees it; *cost receives COMMIT_COST when given. */
static uint32_t list_result(const uint32_t *list, uint32_t words, uint32_t *cost)
{
    uint8_t *state = band_machine();
    uint32_t result = commit_list(state, list, words);
    if (cost != NULL) {
        *cost = gfx2_reg(state, COMMIT_COST);
    }
    gfx2_free(state);
    return result;
}

/* Walks the list without memory on a set that holds the 16 x 8 target, leaving the CP in *cp. */
static uint32_t walk_list(const uint32_t *list, uint32_t words, Gfx2Cp *cp)
{
    static uint8_t set[CONS32_V2_SET_BYTES];
    memset(set, 0, sizeof set);
    for (uint32_t i = 0; i < words; i++) {
        gfx2_le_put(set + 4 * i, list[i]);
    }
    uint8_t *slot = set + CONS32_V2_LIST_BYTES + 64;
    gfx2_le_put(slot, BASE);
    gfx2_le_put(slot + 4, SIZE(16, 8));
    gfx2_le_put(slot + 8, 16);
    gfx2_le_put(slot + 12, SURFACE_VRAM);
    gfx2_cp_reset(cp, set);
    uint8_t *state = gfx2_machine();
    uint32_t index;
    uint32_t code = gfx2_walk(cp, state, &index);
    gfx2_free(state);
    return code;
}

static void fill_buffers(uint8_t *state)
{
    memset(gfx2_tram_output(state, 0), 0x11, GFX2_MIN_OUTPUT);
    memset(gfx2_tram_output(state, 1), 0x22, GFX2_MIN_OUTPUT);
}

static bool all_bytes(const uint8_t *bytes, uint32_t count, uint8_t value)
{
    for (uint32_t i = 0; i < count; i++) {
        if (bytes[i] != value) {
            return false;
        }
    }
    return true;
}

static void band_cost_one(void)
{
    uint32_t cost = 0;
    assert(list_result(one_band, 4, &cost) == 0);
    assert(cost == 4274);
}

static void band_cost_three(void)
{
    uint32_t cost = 0;
    assert(list_result(three_bands, 4, &cost) == 0);
    assert(cost == 4340);
}

static void band_buffers_alternate(void)
{
    uint8_t *state = band_machine();
    fill_buffers(state);
    uint8_t *before = malloc(MEMORY_BYTES);
    assert(before != NULL);
    memcpy(before, gfx2_tram_input(state), MEMORY_BYTES);
    assert(commit_list(state, three_bands, 4) == 0);
    gfx2_run_frame(state);

    const uint8_t *target = gfx2_vram(state) + BASE;
    assert(all_bytes(target, 48, 0x11));
    assert(all_bytes(target + 48, 48, 0x22));
    assert(all_bytes(target + 96, 32, 0x11));

    /* Nothing else moved: with the target restored, all of TRAM and VRAM is as it was. */
    memset(gfx2_vram(state) + BASE, 0, 128);
    assert(memcmp(gfx2_tram_input(state), before, MEMORY_BYTES) == 0);
    assert(cons32_devices_valid(state) == 1);
    free(before);
    gfx2_free(state);
}

/* A 10 x 4 target with STRIDE 12: the buffer pitch is Wp = 12, and a row stores 10 bytes. */
static void band_pitch(void)
{
    uint8_t *state = gfx2_machine();
    put_surface(state, 1, BASE, SIZE(10, 4), 12, SURFACE_VRAM);
    uint8_t *buffer = gfx2_tram_output(state, 0);
    for (uint32_t i = 0; i < 64; i++) {
        buffer[i] = (uint8_t)(i + 1);
    }
    uint8_t *target = gfx2_vram(state) + BASE;
    memset(target, 0xee, 48);
    const uint32_t list[] = {BANDS, 4, ENDB, 0};
    assert(commit_list(state, list, 4) == 0);
    gfx2_run_frame(state);

    assert(target[12 + 9] == 22 && buffer[21] == 22);
    for (uint32_t y = 0; y < 4; y++) {
        for (uint32_t x = 0; x < 10; x++) {
            assert(target[12 * y + x] == 12 * y + x + 1);
        }
        /* The last row's extent ends at its tenth byte, so its padding is not the surface's. */
        assert(y == 3 || (target[12 * y + 10] == 0xee && target[12 * y + 11] == 0xee));
    }
    assert(target[46] == 0xee && target[47] == 0xee);
    gfx2_free(state);
}

static void band_state_carries(void)
{
    const uint32_t list[] = {UNI0, 5, BANDS, 3, FENCE, UNI0, 9, ENDB, 0};
    uint32_t cost = 0;
    assert(list_result(list, 9, &cost) == 0);
    assert(cost == 4347);

    Gfx2Cp cp;
    assert(walk_list(list, 9, &cp) == 0);
    assert(cp.decoded == 1 + 1 + 3 * 3 + 1);
    assert(cp.uniform[0] == 9 && !cp.band.open && cp.ended);
}

static void band_back_role(void)
{
    uint8_t *state = scene_machine();
    fill_buffers(state);
    const uint32_t list[] = {BANDS, 48, ENDB, 0};
    assert(commit_list(state, list, 4) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == 46731);
    gfx2_run_frame(state);

    /* The reset front index is 0, so the back page is page 1. Ten bands alternate buffers. */
    const uint8_t *vram = gfx2_vram(state);
    for (uint32_t band = 0; band < 10; band++) {
        const uint8_t *rows = vram + SCENE_PAGE1 + band * 48 * 640;
        assert(all_bytes(rows, 48 * 640, band % 2 == 0 ? 0x11 : 0x22));
    }
    assert(all_bytes(vram + SCENE_PAGE0, SCENE_BYTES, 0));
    assert(vram[SCENE_PAGE1 + SCENE_BYTES] == 0);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

/* One BANDS of the slot with height h, on a machine holding one surface of each refused kind. */
static uint32_t target_code(uint32_t header, uint32_t height)
{
    uint8_t *state = band_machine();
    put_frame_flags(state, 2);
    put_surface(state, 3, BASE, SIZE(16, 8), 8, UINT32_C(0x80000002));
    put_surface(state, 4, 0, SIZE(16, 8), 16, SURFACE_INPUT);
    put_surface(state, 5, 0, SIZE(64, 64), 64, SURFACE_ROLE(4));
    put_surface(state, 6, UINT32_C(0x00310000), SIZE(1028, 8), 1028, SURFACE_VRAM);
    put_surface(state, 7, UINT32_C(0x00400000), SIZE(640, 480), 640, SURFACE_VRAM);
    const uint32_t list[] = {header, height, ENDB, 0};
    uint32_t result = commit_list(state, list, 4);
    gfx2_free(state);
    return result;
}

static void band_target_codes(void)
{
    assert(target_code(0x22010021, 8) == RESULT(ENCODING, 0));
    assert(target_code(BANDS, 0) == RESULT(ENCODING, 0));
    assert(target_code(BANDS, 1025) == RESULT(ENCODING, 0));
    assert(target_code(BANDS, 1024) == 0);
    assert(target_code(0x22010000, 8) == RESULT(DESCRIPTOR, 0));
    assert(target_code(0x22010002, 8) == RESULT(DESCRIPTOR, 0));
    assert(target_code(0x22010003, 8) == RESULT(DESCRIPTOR, 0));
    assert(target_code(0x22010004, 8) == RESULT(TRANSFER, 0));
    assert(target_code(0x22010005, 8) == RESULT(TRANSFER, 0));
    assert(target_code(0x22010006, 1) == RESULT(BOUNDS, 0));
    assert(target_code(0x22010007, 52) == RESULT(BOUNDS, 0));
    assert(target_code(0x22010007, 51) == 0);
    /* Ruling D1's order: ENCODING before DESCRIPTOR before TRANSFER before BOUNDS. */
    assert(target_code(0x22010000, 0) == RESULT(ENCODING, 0));
    assert(target_code(0x22010004, 1024) == RESULT(TRANSFER, 0));
}

static void band_nesting_codes(void)
{
    const uint32_t in_loop[] = {LOOP2, BANDS, 8, ENDB, ENDL, 0};
    assert(list_result(in_loop, 6, NULL) == RESULT(NESTING, 1));
    const uint32_t in_body[] = {BANDS, 8, BANDS, 8, ENDB, 0};
    assert(list_result(in_body, 6, NULL) == RESULT(NESTING, 2));
    const uint32_t no_band[] = {ENDB, 0};
    assert(list_result(no_band, 2, NULL) == RESULT(NESTING, 0));
    const uint32_t end_in_body[] = {BANDS, 8, 0};
    assert(list_result(end_in_body, 3, NULL) == RESULT(NESTING, 2));
    const uint32_t open_loop[] = {BANDS, 8, LOOP2, ENDB, ENDL, 0};
    assert(list_result(open_loop, 6, NULL) == RESULT(NESTING, 3));
    const uint32_t skip_bands[] = {SKIPZ, BANDS, 8, ENDB, 0};
    assert(list_result(skip_bands, 5, NULL) == RESULT(NESTING, 0));
    const uint32_t skip_endb[] = {BANDS, 8, SKIPZ, ENDB, 0};
    assert(list_result(skip_endb, 5, NULL) == RESULT(NESTING, 2));
    /* ENDB in a routine called from the body has a call open (ruling D3). */
    const uint32_t called_endb[] = {BANDS, 8, 0x02000004, 0, ENDB, 0x03000000};
    assert(list_result(called_endb, 6, NULL) == RESULT(NESTING, 4));
    const uint32_t endb_imm[] = {BANDS, 8, ENDB | 1, 0};
    assert(list_result(endb_imm, 4, NULL) == RESULT(ENCODING, 2));

    /* A balanced loop in the body runs in every band: 3 + 3 x 5 + 160 + 1, and 16 for bytes. */
    const uint32_t balanced[] = {BANDS, 3, LOOP2, FENCE, ENDL, ENDB, 0};
    uint32_t cost = 0;
    assert(list_result(balanced, 7, &cost) == 0);
    assert(cost == 4355);
    Gfx2Cp cp;
    assert(walk_list(balanced, 7, &cp) == 0);
    assert(cp.decoded == 1 + 3 * 6 + 1);

    /* A second band body may follow a closed one. */
    const uint32_t twice[] = {BANDS, 8, ENDB, BANDS, 8, ENDB, 0};
    assert(list_result(twice, 7, &cost) == 0);
    assert(cost == 4274 + 97 + 16);
}

/* BANDS, a body of FENCEs, ENDB and END on the ten-band scene target. */
static uint32_t cap_result(uint32_t fences)
{
    uint8_t *state = scene_machine();
    gfx2_put_list(state, 0, BANDS);
    gfx2_put_list(state, 1, 48);
    for (uint32_t i = 0; i < fences; i++) {
        gfx2_put_list(state, 2 + i, FENCE);
    }
    gfx2_put_list(state, 2 + fences, ENDB);
    gfx2_put_list(state, 3 + fences, 0);
    uint32_t result = gfx2_commit(state);
    gfx2_free(state);
    return result;
}

static void band_cap(void)
{
    assert((cap_result(409) & 0xffu) == CAP);
    assert(cap_result(408) == 0);
}

static void frame_cost_matches(uint8_t *state, const uint32_t *list, uint32_t expected)
{
    assert(commit_list(state, list, 4) == 0);
    assert(gfx2_reg(state, COMMIT_COST) == expected);
    gfx2_run_frame(state);
    assert(gfx2_reg(state, FRAME_COST) == expected);
    gfx2_free(state);
}

static void band_execute_matches(void)
{
    const uint32_t scene[] = {BANDS, 48, ENDB, 0};
    frame_cost_matches(band_machine(), three_bands, 4340);
    frame_cost_matches(scene_machine(), scene, 46731);
}

/* The last band row ends at the last byte of each band buffer, and the first band fills it. */
static void band_buffer_edges(void)
{
    uint8_t *state = gfx2_machine();
    put_surface(state, 1, UINT32_C(0x00400000), SIZE(1024, 64), 1024, SURFACE_VRAM);
    fill_buffers(state);
    const uint32_t list[] = {BANDS, 32, ENDB, 0};
    assert(commit_list(state, list, 4) == 0);
    gfx2_run_frame(state);
    const uint8_t *target = gfx2_vram(state) + UINT32_C(0x00400000);
    assert(all_bytes(target, 32768, 0x11) && all_bytes(target + 32768, 32768, 0x22));
    assert(target[65536] == 0);
    gfx2_free(state);
}

void test_gfx2_band(void)
{
    band_cost_one();
    band_cost_three();
    band_buffers_alternate();
    band_pitch();
    band_state_carries();
    band_back_role();
    band_target_codes();
    band_nesting_codes();
    band_cap();
    band_execute_matches();
    band_buffer_edges();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
