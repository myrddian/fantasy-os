/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cpu_test.h"
#include "video_blit_test.h"

#include <string.h>

#define PENDING UINT32_C(0xf005a000)
#define ACK UINT32_C(0xf005a008)
#define DISK UINT32_C(0xf0054000)
#define MAIL UINT32_C(0xf0055000)
#define SOUND UINT32_C(0xf005b000)

typedef struct {
    uint32_t command, address, data, lanes, reason;
    uint32_t read_value;
} Refusal_Case;

#define READ_REFUSAL(addr, mask, why, value) \
    {CONS32_BUS_READ, (addr), 0, (mask), CONS32_REFUSAL_ ## why, (value)}
#define WRITE_REFUSAL(addr, data, mask, why) \
    {CONS32_BUS_WRITE, (addr), (data), (mask), CONS32_REFUSAL_ ## why, 0}
#define ERROR_CASE(cmd, addr, data, mask) {(cmd), (addr), (data), (mask), 0, 0}

static uint64_t access_bus(uint8_t *state, Refusal_Case test, uint32_t profile, uint32_t waited)
{
    if (test.address >= CONS32_GFX_BASE && test.address < CONS32_GFX_END) {
        return cons32_video_bus_profile(state, test.command, test.address, test.data, test.lanes,
                                        waited, profile);
    }
    return cons32_devices_bus_profile(state, test.command, test.address, test.data, test.lanes,
                                      profile);
}

static void expect_cases(uint8_t *state, const Refusal_Case *cases, uint32_t count)
{
    uint8_t *copy = malloc(CONS32_DEVICE_BYTES);
    assert(copy);
    memcpy(copy, state, CONS32_DEVICE_BYTES);
    for (uint32_t i = 0; i < count; i++) {
        Refusal_Case test = cases[i];
        bool graphics = test.address >= CONS32_GFX_BASE && test.address < CONS32_GFX_END;
        if (graphics) {
            assert(access_bus(state, test, 1, 0) == 0);
            assert(access_bus(state, test, 0, 0) == 0);
        }
        assert(access_bus(state, test, 0, graphics) == BUS_FAILURE);
        uint64_t expected = CONS32_BUS_READY | CONS32_BUS_REFUSED | ((uint64_t)test.reason << 40) |
                            test.read_value;
        assert(access_bus(state, test, 1, graphics) ==
               (test.reason == 0 ? BUS_FAILURE : expected));
        assert(memcmp(copy, state, CONS32_DEVICE_BYTES) == 0);
    }
    free(copy);
}

static void device_register_matrix(uint8_t *state)
{
    static const Refusal_Case cases[] = {
        READ_REFUSAL(PENDING, 5, WIDTH, 0x00ff00ff),
        READ_REFUSAL(ACK, 15, DIRECTION, UINT32_MAX),
        WRITE_REFUSAL(PENDING, 2, 15, DIRECTION),
        WRITE_REFUSAL(0xf0051000, 1, 15, DIRECTION),
        WRITE_REFUSAL(0xf0051004, 1, 15, DIRECTION),
        WRITE_REFUSAL(0xf0051008, 1, 15, DIRECTION),
        WRITE_REFUSAL(0xf0052004, 1, 15, DIRECTION),
        WRITE_REFUSAL(0xf0052014, 1, 15, DIRECTION),
        ERROR_CASE(CONS32_BUS_READ, 0xf005200c, 0, 15),
        ERROR_CASE(CONS32_BUS_WRITE, 0xf005201c, 0, 4),
        READ_REFUSAL(DISK + 520, 15, DIRECTION, UINT32_MAX),
        WRITE_REFUSAL(DISK + 516, 1, 15, DIRECTION),
        WRITE_REFUSAL(DISK + 520, 3, 15, VALUE),
        WRITE_REFUSAL(DISK + 524, 1, 15, DIRECTION),
        READ_REFUSAL(DISK + 524, 3, WIDTH, 0x0000ffff),
        ERROR_CASE(CONS32_BUS_READ, DISK + 528, 0, 15),
        WRITE_REFUSAL(MAIL, 1, 15, DIRECTION),
        WRITE_REFUSAL(MAIL + 4, 1, 15, DIRECTION),
        READ_REFUSAL(MAIL + 8, 15, DIRECTION, UINT32_MAX),
        WRITE_REFUSAL(0xf0056000, 3, 15, VALUE),
        WRITE_REFUSAL(0xf0056004, 0x100, 1, WIDTH),
        WRITE_REFUSAL(SOUND, 2, 15, VALUE),
        WRITE_REFUSAL(SOUND + 0x18, 8, 15, VALUE),
        WRITE_REFUSAL(SOUND + 0x120, 1, 15, DIRECTION),
        WRITE_REFUSAL(SOUND + 0x424, 1, 15, DIRECTION),
        ERROR_CASE(CONS32_BUS_READ, SOUND + 0x10fc, 0, 15),
        ERROR_CASE(CONS32_BUS_WRITE, SOUND + 0x124, 0, 1),
        ERROR_CASE(CONS32_BUS_READ, SOUND + 0x300, 0, 15),
        READ_REFUSAL(REG_SUBMIT, 15, DIRECTION, UINT32_MAX),
        WRITE_REFUSAL(REG_SUBMIT, 2, 15, VALUE),
        WRITE_REFUSAL(REG_RASTER, 2, 15, VALUE),
        WRITE_REFUSAL(REG_FRAME, 1, 15, DIRECTION),
        WRITE_REFUSAL(REG_BUFFER_CONTROL, 4, 15, VALUE),
        WRITE_REFUSAL(REG_BUFFER_STATUS, 1, 15, DIRECTION),
        READ_REFUSAL(REG_BLIT_START, 15, DIRECTION, UINT32_MAX),
        READ_REFUSAL(REG_FLIP, 15, DIRECTION, UINT32_MAX),
        READ_REFUSAL(REG_RELEASE, 15, DIRECTION, UINT32_MAX),
        WRITE_REFUSAL(REG_FLIP, 0, 15, VALUE),
        WRITE_REFUSAL(REG_RELEASE, 2, 15, VALUE),
        WRITE_REFUSAL(REG_BLIT_START, 0, 15, VALUE),
        WRITE_REFUSAL(REG_BLIT_COLOR, 256, 15, VALUE),
        WRITE_REFUSAL(REG_BLIT_COLOR, 256, 1, WIDTH),
        ERROR_CASE(CONS32_BUS_READ, CONS32_VIDEO_BASE + 0xfc, 0, 15),
        ERROR_CASE(CONS32_BUS_READ, CONS32_VIDEO_BASE + 0x28, 0, 1),
        WRITE_REFUSAL(0xf005d000, 1, 15, DIRECTION),
        READ_REFUSAL(0xf005d000, 3, WIDTH, 0xffff),
        ERROR_CASE(CONS32_BUS_WRITE, 0xf005d004, 0, 1),
        ERROR_CASE(CONS32_BUS_READ, 0xf005dffc, 0, 15),
        ERROR_CASE(CONS32_BUS_WRITE, ACK, 0, 0),
        ERROR_CASE(CONS32_BUS_READ, PENDING + 1, 0, 15),
        ERROR_CASE(CONS32_BUS_READ, CONS32_GFX_BASE + CONS32_HIRES_BYTES, 0, 15),
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    expect_cases(state, cases, sizeof cases / sizeof *cases);
    expect_word(state, 0xf0051004, 0);
    expect_word(state, MAIL + 4, 0);
}

static void busy_and_full(uint8_t *state)
{
    static const Refusal_Case cases[] = {
        READ_REFUSAL(DISK, 5, BUSY, 0x00ff00ff),
        WRITE_REFUSAL(DISK, 0xaa, 1, BUSY),
        WRITE_REFUSAL(DISK + 512, 32, 15, BUSY),
        WRITE_REFUSAL(DISK + 520, 2, 15, BUSY),
        WRITE_REFUSAL(DISK + 520, 3, 15, VALUE),
        WRITE_REFUSAL(DISK + 516, 1, 15, DIRECTION),
        WRITE_REFUSAL(MAIL + 8, 0x33, 15, FULL),
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, DISK + 520, 1);
    write_word(state, MAIL + 8, 0x11223344);
    expect_cases(state, cases, sizeof cases / sizeof *cases);
    uint32_t sent = 0;
    assert(cons32_mail_receive(state, &sent) && sent == 0x11223344);
}

static void graphics_locks_and_seals(uint8_t *state)
{
    static const Refusal_Case rendering[] = {
        WRITE_REFUSAL(REG_SUBMIT, 1, 15, BUSY),
        WRITE_REFUSAL(TILE, 0x12345678, 15, LOCKED),
        WRITE_REFUSAL(MAP0, 0x12345678, 3, LOCKED),
        WRITE_REFUSAL(MAP1, 0x12345678, 15, LOCKED),
        WRITE_REFUSAL(0xf0254000, 0x12345678, 15, LOCKED),
    };
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, REG_SCENE_COPPER, 1);
    write_word(state, REG_SUBMIT, 1);
    expect_cases(state, rendering, sizeof rendering / sizeof *rendering);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    set_blit_source(state, TILE, 0, 4);
    set_blit_destination(state, MAP0, 0, 4);
    write_word(state, REG_BLIT_SIZE, 0x00010001);
    write_word(state, REG_BLIT_START, 1);
    static const Refusal_Case blitting[] = {
        WRITE_REFUSAL(REG_SUBMIT, 1, 15, BUSY),
    };
    expect_cases(state, blitting, sizeof blitting / sizeof *blitting);
    /* Blitter operand locks are not refusals (peripherals v10): the access waits, not ready. */
    static const Refusal_Case waiting[] = {
        WRITE_REFUSAL(TILE, 0x12345678, 15, LOCKED),
        WRITE_REFUSAL(MAP0, 0x12345678, 15, LOCKED),
        READ_REFUSAL(MAP0, 15, LOCKED, UINT32_MAX),
    };
    for (uint32_t i = 0; i < sizeof waiting / sizeof *waiting; i++) {
        assert(access_bus(state, waiting[i], 0, 1) == 0);
        assert(access_bus(state, waiting[i], 1, 1) == 0);
    }
    expect_word(state, TILE, 0);
    write_word(state, REG_BLIT_START, 1);
    expect_word(state, REG_BLIT_STATUS, 0x11);

    cons32_devices_reset(state, CONS32_RAM_BYTES);
    write_word(state, REG_BUFFER_CONTROL, 3);
    write_word(state, REG_DISPLAY_COPPER, 1);
    tick(state, FIRST_VBLANK);
    write_word(state, REG_FLIP, 3);
    static const Refusal_Case sealed[] = {
        WRITE_REFUSAL(FB_640, 0x12345678, 15, SEALED),
        WRITE_REFUSAL(FB_1024, 0x12345678, 15, SEALED),
        WRITE_REFUSAL(0xf0258000, 0x12345678, 15, LOCKED),
    };
    expect_cases(state, sealed, sizeof sealed / sizeof *sealed);
    expect_word(state, FB_640, 0);
    expect_word(state, FB_1024, 0);
}

void test_device_refusal(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state);
    device_register_matrix(state);
    busy_and_full(state);
    graphics_locks_and_seals(state);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
