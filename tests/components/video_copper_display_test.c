/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_copper_test.h"

#include <stdlib.h>
#include <string.h>

static void display_fixture(uint8_t *state)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c014, 0x00020001);
    copper_write(state, 0xf005c018, 5);
    copper_write(state, 0xf005c080, 3);
    copper_write(state, 0xf005c084, 0x00030001);
    copper_write(state, 0xf0252014, 0x0a0b0c);
    copper_write(state, 0xf0050000, 0x102030);
    copper_write(state, 0xf005000c, 0x314151);
    assert(vbyte(state, 0xf0000001, 3) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0000000 + 5 * 640 + 2, 3) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0000000 + 5 * 640 + 3, 3) == CONS32_BUS_READY);
    assert(vbyte(state, 0xf0000000 + 6 * 640 + 3, 3) == CONS32_BUS_READY);
    copper_write(state, 0xf005c004, 1);

    copper_move(state, COPPER_DISPLAY_BANK, 0, 2, 0x100, 0x445566);
    copper_move(state, COPPER_DISPLAY_BANK, 1, 2, 0x100, 0x556677);
    copper_move(state, COPPER_DISPLAY_BANK, 2, 4, 0x205, 0x90a0b0);
    copper_move(state, COPPER_DISPLAY_BANK, 3, 5, 1, 0x00030002);
    copper_move(state, COPPER_DISPLAY_BANK, 4, 5, 2, 3);
    copper_move(state, COPPER_DISPLAY_BANK, 5, 5, 4, 3);
    copper_move(state, COPPER_DISPLAY_BANK, 6, 6, 0, 0);
    /* Entry 7 is END. Bytes beyond it are ignored. */
    copper_write(state, COPPER_DISPLAY_BANK + 8 * 8, 0xffffffff);
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
}

static void display_latch(uint8_t *state, uint8_t *pixels)
{
    display_fixture(state);
    copper_tick(state, 266666);
    copper_word(state, COPPER_DISPLAY_STATUS, 0);
    copper_write(state, COPPER_DISPLAY_BANK + 8 * 1 + 4, 0x667788);
    copper_tick(state, 1);
    copper_word(state, COPPER_DISPLAY_STATUS, 1);
    copper_word(state, COPPER_DISPLAY_BANK + 8 * 1 + 4, 0x667788);
    assert(vwrite(state, COPPER_DISPLAY_BANK + 8 * 1 + 4, 0) ==
           (CONS32_BUS_READY | CONS32_BUS_ERROR));

    copper_write(state, 0xf0050000, 0xf0e0d0);
    copper_write(state, 0xf005000c, 0x718191);
    copper_write(state, 0xf0252014, 0xfedcba);
    copper_write(state, 0xf005c080, 0);
    copper_move(state, COPPER_DISPLAY_BANK + COPPER_BANK_SIZE, 0, 0, 0x100, 0xa0b0c0);
    copper_write(state, COPPER_DISPLAY_SELECT, 3);
    copper_compose(state, pixels, 640, 480);

    copper_rgb(pixels, 640, 0, 0, 0x102030);
    copper_rgb(pixels, 640, 1, 0, 0x314151);
    copper_rgb(pixels, 640, 0, 2, 0x667788);
    copper_rgb(pixels, 640, 1, 3, 0x0a0b0c);
    copper_rgb(pixels, 640, 2, 4, 0x90a0b0);
    copper_rgb(pixels, 640, 2, 5, 0x314151);
    copper_rgb(pixels, 640, 3, 5, 0x90a0b0);
    copper_rgb(pixels, 640, 3, 6, 0x314151);
    copper_rgb(pixels, 640, 0, 479, 0x667788);

    uint32_t status = 0;
    assert(cons32_video_peek(state, 0x0a0, &status) && status == 1);
    copper_tick(state, 266667);
    copper_word(state, COPPER_DISPLAY_STATUS, 3);
    copper_write(state, COPPER_DISPLAY_BANK, 0);
    copper_compose(state, pixels, 640, 480);
    copper_rgb(pixels, 640, 0, 0, 0xa0b0c0);
    copper_rgb(pixels, 640, 3, 5, 0x718191);
}

static void display_text_uses_working_palette(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf0056000, 2);
    copper_write(state, 0xf0056008, 0);
    copper_write(state, 0xf0057000, 0x00000300);
    assert(vbyte(state, 0xf0059000, 0x80) == CONS32_BUS_READY);
    copper_write(state, 0xf005000c, 0x112233);
    assert(vbyte(state, 0xf0000001, 3) == CONS32_BUS_READY);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 0, 0x103, 0x445566);
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_tick(state, 266667);
    copper_write(state, 0xf005000c, 0x778899);

    uint8_t *before = malloc(CONS32_DEVICE_BYTES);
    assert(before);
    memcpy(before, state, CONS32_DEVICE_BYTES);
    copper_compose(state, pixels, 640, 480);
    copper_rgb(pixels, 640, 0, 0, 0x778899);
    copper_rgb(pixels, 640, 1, 0, 0x445566);
    assert(memcmp(before, state, CONS32_DEVICE_BYTES) == 0);
    free(before);
}

static void display_last_line_and_bad_list(uint8_t *state, uint8_t *pixels)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    copper_write(state, 0xf005c010, 1);
    copper_write(state, 0xf0050000, 0x010203);
    copper_move(state, COPPER_DISPLAY_BANK, 0, 767, 0x100, 0x040506);
    copper_write(state, COPPER_DISPLAY_SELECT, 1);
    copper_tick(state, 266667);
    copper_compose(state, pixels, 1024, 768);
    copper_rgb(pixels, 1024, 1023, 766, 0x010203);
    copper_rgb(pixels, 1024, 1023, 767, 0x040506);

    uint32_t next = COPPER_DISPLAY_BANK + COPPER_BANK_SIZE;
    copper_move(state, next, 0, 0, 0x100, 0xfedcba);
    copper_move(state, next, 1, 768, 0x100, 0x030201);
    copper_write(state, COPPER_DISPLAY_SELECT, 3);
    copper_tick(state, 266667);
    copper_word(state, COPPER_DISPLAY_STATUS, 0x00010100);
    copper_write(state, 0xf0050000, 0x090807);
    copper_compose(state, pixels, 1024, 768);
    copper_rgb(pixels, 1024, 0, 0, 0x090807);
    copper_rgb(pixels, 1024, 1023, 767, 0x090807);

    copper_move(state, next, 1, 1, 0x2ff, 0xff030201);
    copper_tick(state, 266666);
    copper_word(state, COPPER_DISPLAY_STATUS, 0x00010100);
    copper_write(state, COPPER_DISPLAY_SELECT, 2);
    copper_tick(state, 266667);
    copper_word(state, COPPER_DISPLAY_STATUS, 0);
}

void test_video_copper_display(void)
{
    uint8_t *state = calloc(1, CONS32_DEVICE_BYTES);
    uint8_t *pixels = malloc(CONS32_COMPOSE_MAX_BYTES);
    assert(state && pixels);
    display_latch(state, pixels);
    display_text_uses_working_palette(state, pixels);
    display_last_line_and_bad_list(state, pixels);
    free(pixels);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
