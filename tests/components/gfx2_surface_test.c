/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_list_test.h"

/* Surface descriptors in slots 1-31, checked right after the frame descriptor (ruling T1). Every
 * list here is the zero list, so a result other than 0 comes from a descriptor and reports index
 * 0. */

enum { DESCRIPTOR = 5, BOUNDS = 6 };

/* Slot 0 with the reset page addresses and the given flags. */
static void put_frame(uint8_t *state, uint32_t flags)
{
    static const uint32_t pages[4] = {0x00000000, 0x000C0000, 0x00180000, 0x001CB000};
    for (uint32_t word = 0; word < 4; word++) {
        gfx2_put_slot(state, 0, word, pages[word]);
    }
    gfx2_put_slot(state, 0, 4, (UINT32_C(480) << 16) | 640);
    gfx2_put_slot(state, 0, 5, flags);
}

static void put_surface(uint8_t *state, uint32_t slot, uint32_t base, uint32_t size,
                        uint32_t stride, uint32_t word3)
{
    gfx2_put_slot(state, slot, 0, base);
    gfx2_put_slot(state, slot, 1, size);
    gfx2_put_slot(state, slot, 2, stride);
    gfx2_put_slot(state, slot, 3, word3);
}

/* Commits a fresh machine with slot 1 as given and the frame flags, and returns COMMIT_RESULT. */
static uint32_t surface_result(uint32_t flags, uint32_t base, uint32_t size, uint32_t stride,
                               uint32_t word3)
{
    uint8_t *state = gfx2_machine();
    put_frame(state, flags);
    put_surface(state, 1, base, size, stride, word3);
    uint32_t result = gfx2_commit(state);
    gfx2_free(state);
    return result;
}

static void surface_accept(void)
{
    assert(surface_result(0, 0x00300000, 0x00100010, 16, 0x80000003) == 0);
    assert(surface_result(3, 0x00300000, 0x00100010, 16, 0x80000003) == 0);
    assert(surface_result(0, 0xffffffff, 0, 0, 0x7fffffff) == 0);

    uint8_t *state = gfx2_machine();
    put_surface(state, 7, 0xffffffff, 0xffffffff, 0, 0x7fffffff);
    for (uint32_t word = 4; word < 16; word++) {
        gfx2_put_slot(state, 7, word, 0xffffffff);
    }
    assert(gfx2_commit(state) == 0);
    gfx2_free(state);
}

static void surface_descriptor_codes(void)
{
    assert(surface_result(0, 0x00300000, 0x00100000, 16, 0x80000003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00101001, 16, 0x80000003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00000010, 16, 0x80000003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x10010010, 16, 0x80000003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00100010, 15, 0x80000003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00100010, 16, 0x80000001) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00100010, 16, 0x80000053) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00100010, 16, 0x80005003) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00100010, 16, 0x80000083) == DESCRIPTOR);
    assert(surface_result(3, 0x00000000, 0x00100010, 16, 0x80001013) == DESCRIPTOR);
    assert(surface_result(0, 0x00000000, 0x00100010, 16, 0x80001003) == DESCRIPTOR);
    assert(surface_result(1, 0x00000000, 0x00100010, 16, 0x80002003) == DESCRIPTOR);
    assert(surface_result(3, 0x00000000, 0x00100010, 16, 0x80001003) == 0);

    uint8_t *state = gfx2_machine();
    put_surface(state, 1, 0x00300000, 0x00100010, 16, 0x80000003);
    gfx2_put_slot(state, 1, 4, 1);
    assert(gfx2_commit(state) == DESCRIPTOR);
    gfx2_free(state);
    state = gfx2_machine();
    put_surface(state, 31, 0x00300000, 0x00100010, 16, 0x80000003);
    gfx2_put_slot(state, 31, 15, 0x80000000);
    assert(gfx2_commit(state) == DESCRIPTOR);
    gfx2_free(state);
}

static void surface_row_bytes(void)
{
    assert(surface_result(0, 0x00300000, 0x00010011, 2, 0x80000000) == DESCRIPTOR);
    assert(surface_result(0, 0x00300000, 0x00010011, 3, 0x80000000) == 0);
    assert(surface_result(0, 0x00300000, 0x00010003, 2, 0x80000002) == 0);
    assert(surface_result(0, 0x00300000, 0x00010003, 1, 0x80000002) == DESCRIPTOR);
}

static void surface_bounds(void)
{
    assert(surface_result(3, 0x00FFFFF0, 0x00020010, 16, 0x80000003) == BOUNDS);
    assert(surface_result(3, 65520, 0x00020010, 16, 0x80000013) == BOUNDS);
    assert(surface_result(3, 16380, 0x00010010, 16, 0x80000023) == BOUNDS);
    assert(surface_result(3, 32760, 0x00010010, 16, 0x80000033) == BOUNDS);
    assert(surface_result(3, 32760, 0x00010010, 16, 0x80000043) == BOUNDS);
    assert(surface_result(3, 0, 0x10000010, 0x00100000, 0x80000003) == BOUNDS);
    assert(surface_result(3, 0, 0x10000010, 0x00100000, 0x80000013) == BOUNDS);
    assert(surface_result(3, 0, 0x03010400, 1024, 0x80001003) == BOUNDS);
    assert(surface_result(3, 1, 0x01e00280, 640, 0x80002003) == BOUNDS);
    assert(surface_result(3, 1, 0x01e00280, 640, 0x80004003) == BOUNDS);
    assert(surface_result(3, 0x000BFFF0, 0x00010010, 16, 0x80000003) == BOUNDS);
    assert(surface_result(3, 0x00215FFF, 0x00010002, 2, 0x80000003) == BOUNDS);

    assert(surface_result(3, 0x00FFFFE0, 0x00020010, 16, 0x80000003) == 0);
    assert(surface_result(3, 65504, 0x00020010, 16, 0x80000013) == 0);
    assert(surface_result(3, 0, 0x03000400, 1024, 0x80003003) == 0);
    assert(surface_result(3, 0, 0x01e00280, 640, 0x80002003) == 0);
    assert(surface_result(3, 0x00216000, 0x00010010, 16, 0x80000003) == 0);
    assert(surface_result(0, 0x000BFFF0, 0x00010010, 16, 0x80000003) == 0);
    assert(surface_result(1, 0x00180000, 0x00010010, 16, 0x80000003) == 0);
}

/* Each surface is checked whole, descriptor then bounds, in slot order. */
static void surface_order(void)
{
    uint8_t *state = gfx2_machine();
    put_surface(state, 2, 0x00FFFFF0, 0x00020010, 16, 0x80000003);
    put_surface(state, 3, 0x00300000, 0x00100000, 16, 0x80000003);
    assert(gfx2_commit(state) == BOUNDS);
    gfx2_free(state);

    state = gfx2_machine();
    put_surface(state, 2, 0x00300000, 0x00100000, 16, 0x80000003);
    put_surface(state, 3, 0x00FFFFF0, 0x00020010, 16, 0x80000003);
    assert(gfx2_commit(state) == DESCRIPTOR);
    gfx2_free(state);

    /* The frame descriptor comes first: a malformed one hides a bad surface. */
    state = gfx2_machine();
    gfx2_put_slot(state, 0, 0, 2);
    put_surface(state, 1, 0x00FFFFF0, 0x00020010, 16, 0x80000003);
    assert(gfx2_commit(state) == DESCRIPTOR);
    gfx2_free(state);

    /* A refusal comes before any list check, at index 0. */
    state = gfx2_machine();
    gfx2_put_list(state, 0, 0xff000000);
    put_surface(state, 1, 0x00FFFFF0, 0x00020010, 16, 0x80000003);
    assert(gfx2_commit(state) == BOUNDS);
    gfx2_free(state);
}

void test_gfx2_surface(void)
{
    surface_accept();
    surface_descriptor_codes();
    surface_row_bytes();
    surface_bounds();
    surface_order();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
