/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include "../../hardware/devices/video_extension_internal.h"
#include "../../hardware/devices/video_internal.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void register_write_rules(uint8_t *state)
{
    assert(vwrite(state, 0xf005c010, 1) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c010) == (CONS32_BUS_READY | 1));
    assert(vwrite(state, 0xf005c010, 2) == BUS_FAILURE);
    assert(vread(state, 0xf005c010) == (CONS32_BUS_READY | 1));
    assert(vwrite(state, 0xf005c014, 0x01e00281) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c014, 0x01e10280) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c014, 0) == BUS_FAILURE);
    assert(vread(state, 0xf005c014) == (CONS32_BUS_READY | 0x01e00280));
    assert(vwrite(state, 0xf005c040, 0x1000) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c040, 0x30) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c060, 0x2000) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c060, 0x1000) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c060) == (CONS32_BUS_READY | 0x1000));
    assert(vwrite(state, 0xf005c080, 4) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c090, 256) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c068, 0x80000000) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c068) == (CONS32_BUS_READY | 0x80000000));
    assert(vread(state, 0xf005c004) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c000, 1) == BUS_FAILURE);
    assert(vread(state, 0xf005c0bc) == BUS_FAILURE);
    assert(vbyte(state, 0xf005c010, 0) == BUS_FAILURE);
    assert(vread(state, 0xf005c010) == (CONS32_BUS_READY | 1));
}

static void window_regions(uint8_t *state)
{
    const struct {
        uint32_t address, offset;
    } regions[] = {
        {0xf0100000, 35987200}, {0xf01bffff, 36773631}, {0xf0200000, 36773632},
        {0xf0240000, 37035776}, {0xf0248000, 37068544}, {0xf0250000, 37101312},
        {0xf0252000, 37109504}, {0xf0254000, 37727104}, {0xf0256000, 37735296},
        {0xf0258000, 37743488}, {0xf025bfff, 37759871}, {0xf0260000, 37759872},
        {0xf029ffff, 38022015}, {0xf02a0000, 40209280}, {0xf02abfff, 40258431},
        {0xf02b0000, 40258432}, {0xf02b7fff, 40291199},
    };
    for (size_t i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        uint32_t address = regions[i].address;
        uint32_t lane = address & 3;
        uint8_t value = (uint8_t)(i + 7);
        assert(vbyte(state, address, value) == CONS32_BUS_READY);
        assert(state[regions[i].offset] == value);
        assert(vread(state, address - lane) == (CONS32_BUS_READY | (uint32_t)value << (8 * lane)));
    }
    assert(vread(state, 0xf01c0000) == BUS_FAILURE);
    assert(vread(state, 0xf0252400) == BUS_FAILURE);
    assert(vread(state, 0xf025c000) == BUS_FAILURE);
    assert(vread(state, 0xf02ac000) == BUS_FAILURE);
    assert(vread(state, 0xf02b8000) == BUS_FAILURE);
    assert(vread(state, 0xf02ffffc) == BUS_FAILURE);
    assert(cons32_video_bus(state, CONS32_BUS_READ, 0xf02ffffc, 0, 15, 0) == 0);
    assert(vread(state, 0xf0300000) == BUS_FAILURE);
    assert(vread(state, 0xf0100001) == BUS_FAILURE);
    assert(vaccess(state, CONS32_BUS_READ, 0xf0100000, 0, 0) == BUS_FAILURE);
    assert(cons32_video_bus(state, CONS32_BUS_READ, 0xf0100000, 0, 15, 0) == 0);
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, 0xf0100000, 0xff, 1, 0) == 0);
    assert(state[35987200] == 7);
    assert(cons32_video_bus(state, CONS32_BUS_READ, 0xf0100000, 0, 8, 1) == CONS32_BUS_READY);
}

static void extension_register_rules(uint8_t *state)
{
    assert(vread(state, 0xf005c0c0) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c0c4) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c0c0, 0) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c094, 3) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c094, 4) == BUS_FAILURE);
    assert(vread(state, 0xf005c094) == (CONS32_BUS_READY | 3));
    assert(vbyte(state, 0xf005c094, 1) == BUS_FAILURE);
    assert(vwrite(state, 0xf005c0ec, 255) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c0ec, 256) == BUS_FAILURE);
    assert(vread(state, 0xf005c0ec) == (CONS32_BUS_READY | 255));
    assert(vwrite(state, 0xf005c0d4, 0xffffffff) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c0d4) == (CONS32_BUS_READY | 0xffffffff));
    assert(cons32_video_bus(state, CONS32_BUS_WRITE, 0xf0260000, 1, 15, 0) == 0);
}

static void framebuffer_access_uses_physical_surface(uint8_t *state)
{
    const uint32_t legacy = 0xf0000000;
    const uint32_t hires = 0xf0100000;
    const uint32_t scratch = 0xf0260000;
    video_extension_write(state, VIDEO_BUFFER_ACTIVE, 3);
    video_extension_write(state, VIDEO_BUFFER_FRONT, 2);
    assert(vwrite(state, legacy, 17) == CONS32_BUS_READY);
    assert(vwrite(state, hires, 18) == CONS32_BUS_READY);
    assert(state[38329216] == 17);
    assert(state[38636416] == 18);
    assert(state[0] == 0);
    assert(vread(state, 0xf005c0a8) == (CONS32_BUS_READY | 0x23));

    video_extension_write(state, VIDEO_BUFFER_PENDING, 1);
    assert(vwrite(state, legacy, 19) == BUS_FAILURE);
    assert(vread(state, legacy) == (CONS32_BUS_READY | 17));

    video_extension_write(state, VIDEO_BLIT_REMAINING, 1);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_SRC, VIDEO_SURFACE_1024_PAGE0);
    video_extension_write(state, VIDEO_BLIT_ACTIVE_DST, VIDEO_SURFACE_SCRATCH);
    /* Blitter operand locks wait, not ready (peripherals v10). */
    assert(vwrite(state, hires, 19) == 0);
    assert(vread(state, hires) == (CONS32_BUS_READY | 18));
    assert(vread(state, scratch) == 0);
    assert(vwrite(state, scratch, 19) == 0);
}

static void peek_no_side_effects(uint8_t *state)
{
    uint8_t *saved = malloc(CONS32_DEVICE_BYTES);
    assert(saved != NULL);
    video_write(state, VIDEO_FRAME, 0x12345678);
    video_write(state, VIDEO_DROPPED, 1);
    memcpy(saved, state, CONS32_DEVICE_BYTES);

    uint32_t value = 99;
    assert(cons32_video_peek(state, 0x000, &value) == 1 && value == 4);
    assert(cons32_video_peek(state, 0x008, &value) == 1 && value == 0x12345678);
    assert(cons32_video_peek(state, 0x004, &value) == 0 && value == 0x12345678);
    assert(cons32_video_peek(state, 0x005, &value) == 0 && value == 0x12345678);
    assert(memcmp(state, saved, CONS32_DEVICE_BYTES) == 0);
    free(saved);
    video_write(state, VIDEO_DROPPED, 0);
}

static void submit_and_busy_access(uint8_t *state)
{
    assert(vwrite(state, 0xf005c004, 0) == BUS_FAILURE);
    assert(vread(state, 0xf005c000) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    assert(vread(state, 0xf005c000) == (CONS32_BUS_READY | 1));
    assert(vread(state, 0xf005c024) == (CONS32_BUS_READY | 512));
    assert(video_read(state, VIDEO_REMAINING) == 512);
    assert(vwrite(state, 0xf005c004, 1) == BUS_FAILURE);

    const uint32_t frozen[] = {0xf0200000, 0xf0240000, 0xf0248000};
    for (size_t i = 0; i < sizeof(frozen) / sizeof(frozen[0]); i++) {
        assert(vread(state, frozen[i]) == (CONS32_BUS_READY | (9 + i)));
        assert(vwrite(state, frozen[i], 0xffffffff) == BUS_FAILURE);
        assert(vread(state, frozen[i]) == (CONS32_BUS_READY | (9 + i)));
    }
    assert(vbyte(state, 0xf0100000, 14) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0250000, 15) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0252000, 16) == CONS32_BUS_READY);
}

void test_video_bus(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    register_write_rules(state);
    window_regions(state);
    peek_no_side_effects(state);
    submit_and_busy_access(state);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    extension_register_rules(state);
    framebuffer_access_uses_physical_surface(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
