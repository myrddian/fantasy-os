/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include <string.h>

#define PAGE UINT32_C(0xf005c000)
#define IRQ_PENDING_ADDRESS UINT32_C(0xf005a000)
#define VBLANK_EDGES UINT32_C(266667)

static void reset_bindings(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_le(gfx2_gfx_word(state, 0)) == 1);
    assert(gfx2_le(gfx2_gfx_word(state, 20)) == 0);
    assert(gfx2_le(gfx2_gfx_word(state, 21)) == 0xc0000);
    assert(gfx2_le(gfx2_gfx_word(state, 22)) == 0x180000);
    assert(gfx2_le(gfx2_gfx_word(state, 23)) == 0x1cb000);
    assert(gfx2_le(gfx2_gfx_word(state, 24)) == ((480u << 16) | 640u));
    for (uint32_t word = 1; word < CONS32_V2_GFX_WORDS; word++) {
        if (word < 20 || word > 24) {
            assert(gfx2_le(gfx2_gfx_word(state, word)) == 0);
        }
    }
    /* V1 engine words stay zero: scene size, render state, back and front sizes. */
    assert(gfx2_le(gfx2_video_word(state, 1)) == 0);
    assert(gfx2_le(gfx2_video_word(state, 7)) == 0);
    assert(gfx2_le(gfx2_video_word(state, 32)) == 0);
    assert(gfx2_le(gfx2_video_word(state, 33)) == 0);
    assert(gfx2_le(gfx2_video_word(state, 16)) == ((768u << 16) | 1024u));

    /* Reset zeroes VRAM, TRAM and the bank sets, and restores the word values. */
    uint8_t *vram = gfx2_vram(state);
    vram[0] = 9;
    vram[GFX2_MIN_VRAM - 1] = 9;
    state[CONS32_DEVICE_V2_BASE_BYTES] = 9;
    state[CONS32_V2_BANK_SETS_OFFSET + 5] = 9;
    gfx2_le_put(gfx2_gfx_word(state, 21), 4);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vram[0] == 0 && vram[GFX2_MIN_VRAM - 1] == 0);
    assert(state[CONS32_DEVICE_V2_BASE_BYTES] == 0 && state[CONS32_V2_BANK_SETS_OFFSET + 5] == 0);
    assert(gfx2_le(gfx2_gfx_word(state, 21)) == 0xc0000);
    gfx2_free(state);
}

/* True when the machine is valid with one word replaced. The word is restored. */
static bool valid_with(uint8_t *state, uint8_t *word, uint32_t value)
{
    uint32_t saved = gfx2_le(word);
    gfx2_le_put(word, value);
    bool valid = cons32_devices_valid(state) != 0;
    gfx2_le_put(word, saved);
    return valid;
}

static void validity(void)
{
    uint8_t *state = gfx2_machine();
    assert(cons32_devices_valid(state) == 1);
    const uint32_t zero_video[] = {1, 12, 23, 24, 27, 34, 41, 63};
    for (uint32_t i = 0; i < sizeof zero_video / sizeof zero_video[0]; i++) {
        assert(!valid_with(state, gfx2_video_word(state, zero_video[i]), 1));
    }
    const uint32_t zero_extension[] = {0, 2, 5, 6, 11, 12, 30, 31};
    for (uint32_t i = 0; i < sizeof zero_extension / sizeof zero_extension[0]; i++) {
        assert(!valid_with(state, gfx2_extension_word(state, zero_extension[i]), 1));
    }
    assert(!valid_with(state, gfx2_video_word(state, 0), 2));
    assert(!valid_with(state, gfx2_extension_word(state, 1), 4));
    state[CONS32_PALETTE_OFFSET - 1] = 1;
    assert(cons32_devices_valid(state) == 0);
    state[CONS32_PALETTE_OFFSET - 1] = 0;

    /* Graphics V2 word ranges, bindings inside VRAM and reserved words. */
    const uint32_t bad[][2] = {
        {0, 4},  {1, 3},  {2, 4},  {3, 2},  {4, 2},  {5, 2},  {16, 5121},
        {17, 2}, {18, 2}, {19, 1}, {20, 2}, {21, GFX2_MIN_VRAM},
        {20, GFX2_MIN_VRAM - 786428}, {23, GFX2_MIN_VRAM - 307196},
        {24, 0}, {24, 641}, {24, (481u << 16) | 1}, {24, (480u << 16) | 640u | 0x400},
        {25, 1}, {31, 1}, {34, 3}, {35, 5}, {42, 1}, {47, 1}, {64, 1}, {255, 1},
    };
    for (uint32_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!valid_with(state, gfx2_gfx_word(state, bad[i][0]), bad[i][1]));
    }
    assert(valid_with(state, gfx2_gfx_word(state, 20), GFX2_MIN_VRAM - 786432));
    assert(valid_with(state, gfx2_gfx_word(state, 23), GFX2_MIN_VRAM - 307200));
    assert(valid_with(state, gfx2_gfx_word(state, 0), 3));
    assert(valid_with(state, gfx2_gfx_word(state, 24), (1u << 16) | 1u));

    /* Interrupt bits 9 and 10 are V2 sources, and bit 7, BLIT, never rises in peripherals v14. */
    assert(gfx2_write(state, IRQ_PENDING_ADDRESS + 4, 0x7ff) == CONS32_BUS_READY);
    assert(cons32_devices_valid(state) == 1);
    uint8_t *pending = state + CONS32_FONT_OFFSET + CONS32_FONT_BYTES + 4 * 22;
    assert(valid_with(state, pending, 0x77f));
    assert(!valid_with(state, pending, 0x80));
    assert(!valid_with(state, pending, 0x800));
    gfx2_free(state);
}

static void tick_latches_display(void)
{
    uint8_t *state = gfx2_machine();
    assert(gfx2_write(state, PAGE + 0x080, 1) == CONS32_BUS_READY);
    assert(gfx2_write(state, 0xf0252000, 0x123456) == CONS32_BUS_READY);
    for (uint32_t edge = 1; edge < VBLANK_EDGES; edge++) {
        cons32_devices_tick(state);
    }
    assert(gfx2_read(state, PAGE + 0x008) == CONS32_BUS_READY);
    assert(gfx2_le(gfx2_video_word(state, 18)) == 0);
    cons32_devices_tick(state);
    assert(gfx2_read(state, PAGE + 0x008) == (CONS32_BUS_READY | 1));
    assert(gfx2_read(state, IRQ_PENDING_ADDRESS) & (1u << 6));
    assert(gfx2_le(gfx2_video_word(state, 18)) == 1);
    assert(gfx2_le(state + CONS32_V2_SCENE_PALETTE_OFFSET + 1024) == 0x123456);

    /* No V1 engine ran: its words are still zero and the machine is still valid. */
    const uint32_t v1_words[] = {1, 23, 24, 27, 28, 32, 33, 34, 41, 44};
    for (uint32_t i = 0; i < sizeof v1_words / sizeof v1_words[0]; i++) {
        assert(gfx2_le(gfx2_video_word(state, v1_words[i])) == 0);
    }
    assert(gfx2_le(gfx2_gfx_word(state, 10)) == 0);
    assert(cons32_devices_valid(state) == 1);
    gfx2_free(state);
}

static void compose_from_vram(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t capacity = 3 * 1024 * 768;
    uint8_t *rgb = malloc(capacity);
    assert(rgb != NULL);
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t *vram = gfx2_vram(state);

    vram[0] = 0xff;
    vram[640 + 1] = 0xe0;
    vram[0xc0000] = 0x03;
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(width == 640 && height == 480);
    assert(rgb[0] == 255 && rgb[1] == 255 && rgb[2] == 255);
    assert(rgb[3] == 0 && rgb[4] == 0 && rgb[5] == 0);
    uint8_t *pixel = rgb + 3 * (640 + 1);
    assert(pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 0);

    /* The front raster index selects page 1. */
    gfx2_le_put(gfx2_gfx_word(state, 4), 1);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 255);

    /* The scene comes from the front scene page where the raster shows the key. */
    gfx2_le_put(gfx2_gfx_word(state, 4), 0);
    gfx2_le_put(gfx2_video_word(state, 18), 1);
    vram[0x180000] = 0x1c;
    vram[0x1cb000] = 0xe0;
    memset(vram, 0, 2);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 0 && rgb[1] == 255 && rgb[2] == 0);
    gfx2_le_put(gfx2_gfx_word(state, 5), 1);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 255 && rgb[1] == 0 && rgb[2] == 0);

    /* A scene binding past VRAM shows no scene, and a raster binding past VRAM shows black. */
    gfx2_le_put(gfx2_gfx_word(state, 23), GFX2_MIN_VRAM - 4);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    assert(rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0);
    vram[0] = 0xff;
    gfx2_le_put(gfx2_gfx_word(state, 20), GFX2_MIN_VRAM - 4);
    memset(rgb, 7, capacity);
    assert(cons32_video_compose(state, rgb, capacity, &width, &height) == 1);
    for (uint32_t i = 0; i < 3 * 640 * 480; i++) {
        assert(rgb[i] == 0);
    }
    free(rgb);
    free(state);
}

void test_gfx2_reset(void)
{
    reset_bindings();
    validity();
    tick_latches_display();
    compose_from_vram();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
