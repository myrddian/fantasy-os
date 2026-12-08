/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_blit_test.h"

#include <stdlib.h>

static void copy_and_locks(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, SCRATCH, 0x000c0b00);
    write_word(state, SCRATCH + 4, 0x1f001615);
    write_word(state, SCRATCH + 8, 0x20);
    write_word(state, MAP0, 0xa5a5a5a5);
    write_word(state, MAP0 + 4, 0xa5a5a5a5);
    write_word(state, MAP0 + 8, 0xa5a5a5a5);
    set_blit_source(state, SCRATCH + 1, 0, 3);
    set_blit_destination(state, MAP0, 0, 4);
    write_word(state, REG_BLIT_SIZE, 0x00030002);
    write_word(state, REG_BLIT_START, 1);

    /* Source row starts 1, 4, 7 cost five beats. The destination costs three. */
    expect_word(state, REG_BLIT_EDGES, 72);
    expect_word(state, REG_BLIT_REMAINING, 72);
    expect_word(state, REG_BLIT_STATUS, 1);
    expect_word(state, SCRATCH, 0x000c0b00);
    /* Operand locks wait, not ready, until the blit retires (peripherals v10). */
    assert(vwrite(state, SCRATCH + 128, 0) == 0);
    assert(vwrite(state, MAP0 + 128, 0) == 0);
    assert(vread(state, MAP0 + 128) == 0);
    write_word(state, MAP1, 42);
    assert(vwrite(state, REG_SUBMIT, 1) == BUS_FAILURE);
    write_word(state, REG_BLIT_DST, MAP1);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 0x11);
    expect_word(state, REG_BLIT_EDGES, 72);

    tick(state, 71);
    expect_word(state, REG_BLIT_REMAINING, 1);
    assert(vread(state, MAP0) == 0);
    tick(state, 1);
    expect_word(state, REG_BLIT_REMAINING, 0);
    expect_word(state, REG_BLIT_STATUS, 0x10);
    expect_word(state, MAP0, 0xa5a50c0b);
    expect_word(state, MAP0 + 4, 0xa5a51615);
    expect_word(state, MAP0 + 8, 0xa5a5201f);
    expect_word(state, MAP1, 42);
    write_word(state, SCRATCH, 0);
}

static void rejected_geometry_and_noop(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_blit_source(state, 0x12345678, 0xdeadbeef, 0);
    set_blit_destination(state, TILE, 0, 1);
    write_word(state, REG_BLIT_SIZE, 0x00010001);
    write_word(state, REG_BLIT_COLOR, 0xfe);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_EDGES, 42);
    tick(state, 42);
    expect_word(state, TILE, 0xfe);

    assert(vwrite(state, REG_BLIT_START, 0) == BUS_FAILURE);
    assert(vwrite(state, REG_BLIT_START, 6) == BUS_FAILURE); /* 4 expand and 5 line since v11 */
    assert(vread(state, REG_BLIT_START) == BUS_FAILURE);
    expect_word(state, REG_BLIT_STATUS, 0);
    set_blit_destination(state, FB_640, 0, 0);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 0x30);
    expect_word(state, REG_BLIT_EDGES, 42);

    set_blit_destination(state, MAP0 + 32767, 0, UINT32_MAX);
    write_word(state, REG_BLIT_SIZE, 0x00020001);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 0x40);
    expect_word(state, MAP0 + 32764, 0);
    expect_word(state, MAP1, 0);

    /* Clipping removes the source entirely. There are no retained raw destination rows. */
    set_blit_source(state, FB_640, 0x80007fff, 0);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_STATUS, 0);
    expect_word(state, REG_BLIT_EDGES, 0);
    expect_word(state, REG_BLIT_REMAINING, 0);
    expect_word(state, MAP0 + 32764, 0);

    write_word(state, REG_BLIT_DST_XY, 1);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_STATUS, 0x40);
}

static void render_interlock(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_blit_destination(state, TILE, 0, 1);
    write_word(state, REG_BLIT_SIZE, 0x00010001);
    write_word(state, REG_SUBMIT, 1);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 0x20);
    expect_word(state, REG_BLIT_EDGES, 0);
    tick(state, 512);
    expect_word(state, REG_STATUS, 2);
    write_word(state, REG_BLIT_START, 2);
    expect_word(state, REG_BLIT_STATUS, 1);
    tick(state, 42);
    expect_word(state, REG_BLIT_STATUS, 0);
}

static void overlapping_rows(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, SCRATCH, 0x04030201);
    write_word(state, SCRATCH + 4, 0x08070605);
    write_word(state, SCRATCH + 8, 0x0c0b0a09);

    set_blit_source(state, SCRATCH, 0, 6);
    set_blit_destination(state, SCRATCH + 2, 0, 2);
    write_word(state, REG_BLIT_SIZE, 0x00020002);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_STATUS, 0x50);
    expect_word(state, SCRATCH, 0x04030201);
    expect_word(state, SCRATCH + 4, 0x08070605);
    expect_word(state, SCRATCH + 8, 0x0c0b0a09);

    set_blit_source(state, SCRATCH, 0, 4);
    set_blit_destination(state, SCRATCH + 3, 0, 4);
    write_word(state, REG_BLIT_SIZE, 0x00020003);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_EDGES, 64);
    tick(state, 64);
    expect_word(state, SCRATCH, 0x01030201);
    expect_word(state, SCRATCH + 4, 0x05070302);
    expect_word(state, SCRATCH + 8, 0x0c0b0706);

    set_blit_source(state, SCRATCH + 3, 0, 4);
    set_blit_destination(state, SCRATCH, 0, 4);
    write_word(state, REG_BLIT_START, 1);
    tick(state, 64);
    expect_word(state, SCRATCH, 0x01030201);
    expect_word(state, SCRATCH + 4, 0x05070605);
    expect_word(state, SCRATCH + 8, 0x0c0b0706);
}

static void keyed_overlap(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, SCRATCH, 0x03020001);
    write_word(state, SCRATCH + 4, 0x08070604);
    set_blit_source(state, SCRATCH, 0, 4);
    set_blit_destination(state, SCRATCH + 1, 0, 4);
    write_word(state, REG_BLIT_SIZE, 0x00010004);
    write_word(state, REG_BLIT_START, 3);
    expect_word(state, REG_BLIT_EDGES, 50);
    tick(state, 50);
    expect_word(state, SCRATCH, 0x02020101);
    expect_word(state, SCRATCH + 4, 0x08070603);
}

static void jointly_clipped_framebuffers(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, FB_640 + 479 * 640, 0x04030201);
    write_word(state, REG_BUFFER_CONTROL, 2);
    tick(state, FIRST_VBLANK);
    write_word(state, FB_1024 + 1020, 0xa5a5a5a5);

    set_blit_source(state, FB_640, 0x01deffff, 0);       /* (-1, 478) */
    set_blit_destination(state, FB_1024, 0xffff03fd, 0); /* (1021, -1) */
    write_word(state, REG_BLIT_SIZE, 0x00040005);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_EDGES, 44);
    tick(state, 44);
    expect_word(state, FB_1024 + 1020, 0x0201a5a5);
    expect_word(state, FB_1024 + 2044, 0);

    write_word(state, SCRATCH, 0x04030201);
    set_blit_source(state, SCRATCH, 0, 4);
    set_blit_destination(state, FB_1024, 0x0001fffe, 0); /* (-2, 1) */
    write_word(state, REG_BLIT_SIZE, 0x00010004);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_EDGES, 44);
    tick(state, 44);
    expect_word(state, FB_1024 + 1024, 0x0403);
}

void test_video_blit(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    copy_and_locks(state);
    rejected_geometry_and_noop(state);
    render_interlock(state);
    overlapping_rows(state);
    keyed_overlap(state);
    jointly_clipped_framebuffers(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
