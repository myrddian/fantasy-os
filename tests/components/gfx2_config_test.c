/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "gfx2_test.h"

#include <string.h>

#define CONFIG_OFFSET UINT32_C(33872164)

static void config_sizes(void)
{
    assert(cons32_devices_bytes(1, 0, 0, 0, 0) == 40294272);
    assert(cons32_devices_bytes(2, GFX2_MIN_INPUT, GFX2_MIN_MAP, GFX2_MIN_OUTPUT,
                                GFX2_MIN_VRAM) == GFX2_MIN_BYTES);
    assert(cons32_devices_bytes(2, 1u << 20, 1u << 18, 1u << 18, 1u << 28) == 306441088);
    assert(cons32_devices_bytes(1, GFX2_MIN_INPUT, 0, 0, 0) == 0);
    assert(cons32_devices_bytes(2, 3 * GFX2_MIN_INPUT, GFX2_MIN_MAP, GFX2_MIN_OUTPUT,
                                GFX2_MIN_VRAM) == 0);
    assert(cons32_devices_bytes(2, GFX2_MIN_INPUT / 2, GFX2_MIN_MAP, GFX2_MIN_OUTPUT,
                                GFX2_MIN_VRAM) == 0);
    assert(cons32_devices_bytes(2, 2u << 20, GFX2_MIN_MAP, GFX2_MIN_OUTPUT, GFX2_MIN_VRAM) == 0);
    assert(cons32_devices_bytes(2, GFX2_MIN_INPUT, GFX2_MIN_MAP, GFX2_MIN_OUTPUT, 1u << 29) == 0);
    assert(cons32_devices_bytes(3, 0, 0, 0, 0) == 0);
    assert(cons32_devices_bytes(0, 0, 0, 0, 0) == 0);
    assert(CONS32_DEVICE_V2_BASE_BYTES == 36170624);
}

static void config_roundtrip(void)
{
    uint8_t *state = gfx2_machine();
    uint32_t words[5] = {0};
    assert(cons32_devices_config(state, words) == 1);
    assert(words[0] == 2 && words[1] == GFX2_MIN_INPUT && words[2] == GFX2_MIN_MAP);
    assert(words[3] == GFX2_MIN_OUTPUT && words[4] == GFX2_MIN_VRAM);
    assert(gfx2_le(state + CONFIG_OFFSET) == 2);
    assert(gfx2_le(state + CONFIG_OFFSET + 16) == GFX2_MIN_VRAM);
    cons32_devices_reset(state, CONS32_RAM_BYTES);
    assert(cons32_devices_config(state, words) == 1 && words[0] == 2);
    gfx2_free(state);

    uint8_t *small = calloc(GFX2_MIN_BYTES, 1);
    assert(small != NULL);
    assert(cons32_devices_configure(small, GFX2_MIN_BYTES - 1, 2, GFX2_MIN_INPUT, GFX2_MIN_MAP,
                                    GFX2_MIN_OUTPUT, GFX2_MIN_VRAM) == 0);
    assert(gfx2_le(small + CONFIG_OFFSET) == 0);
    assert(cons32_devices_config(small, words) == 1 && words[0] == 1 && words[4] == 0);
    small[CONFIG_OFFSET] = 7;
    assert(cons32_devices_config(small, words) == 0);
    free(small);
}

void test_gfx2_config(void)
{
    config_sizes();
    config_roundtrip();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
