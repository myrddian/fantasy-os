/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "video_test.h"

#include <assert.h>
#include <stdlib.h>

static void priority_scene(uint8_t *state, uint32_t bg0, uint32_t bg1, uint32_t sprite_2,
                           uint32_t sprite_5, uint32_t sprite_9, uint8_t sprite_5_pixel,
                           uint8_t expected)
{
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(vwrite(state, 0xf005c018, 77) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c040, bg0) == CONS32_BUS_READY);
    assert(vwrite(state, 0xf005c060, bg1) == CONS32_BUS_READY);
    put_map(state, 0, 2, 2, 0x200a);
    put_map(state, 1, 2, 2, 0x200b);
    put_tile_pixel(state, 10, 4, 4, 8);
    put_tile_pixel(state, 11, 4, 4, 9);
    put_tile_pixel(state, 12, 0, 0, 2);
    put_tile_pixel(state, 13, 0, 0, sprite_5_pixel);
    put_tile_pixel(state, 14, 0, 0, 5);
    assert(put_sprite(state, 2, (uint32_t[16]){0x00140014, 0, 12, sprite_2}));
    assert(put_sprite(state, 5, (uint32_t[16]){0x00140014, 0, 13, sprite_5}));
    assert(put_sprite(state, 9, (uint32_t[16]){0x00140014, 0, 14, sprite_9}));

    assert(vwrite(state, 0xf005c004, 1) == CONS32_BUS_READY);
    const uint8_t *back = state + CONS32_SCENE_OFFSET + CONS32_SCENE_BYTES;
    assert(back[20 * 640 + 20] == expected);
}

void test_video_priority(void)
{
    uint8_t *state = calloc(CONS32_DEVICE_BYTES, 1);
    assert(state != NULL);

    /* Sprite index wins a tie, then the next sprite and then BG0. */
    priority_scene(state, 3, 3, 0x221, 0x311, 0x311, 4, 52);
    priority_scene(state, 3, 3, 0x221, 0x310, 0x311, 4, 53);
    priority_scene(state, 3, 3, 0x221, 0x310, 0x310, 4, 40);

    /* Priority zero puts BG1 or sprite 2 in front. */
    priority_scene(state, 3, 1, 0x221, 0x311, 0x311, 4, 41);
    priority_scene(state, 3, 3, 0x201, 0x311, 0x311, 4, 34);

    priority_scene(state, 3, 3, 0x221, 0x311, 0x311, 0, 53);
    priority_scene(state, 0, 0, 0x220, 0x310, 0x310, 4, 77);
    free(state);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
