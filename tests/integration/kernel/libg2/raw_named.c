/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* What raw lists name for g2_asset_free (spec/abi/libg2-v1.md#raw-list-mode), part of the raw
 * probe (raw.c). */

#define OP_FILL 0x35u
#define RASTER_BACK 0x80001003u /* VALID, VRAM, 8 bpp, display role 1 */
#define SURFACE_8BPP 0x80000003u
#define FOREVER 0xffffffffu
#define SLOT_RASTER 3u
#define SLOT_ASSET 5u

static uint8_t bytes[64];

/* begin_withdraws: a surface an owner part left in slot 3 is withdrawn at g2_raw_begin, so after
 * its asset is freed a new asset over the same extent uploads while a raw list runs freely. */
int32_t probe_raw_begin_withdraws(void)
{
    static const uint32_t list[1] = {45u};
    ProbeTransfer t = {OP_FILL, 0, 0, 0, 0, 4u | 4u << 16, 7u, 0, 0};
    uint32_t first = 0, second = 0, fence = 0, done = 0;

    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &first));
    OK(g2_slot_wait(true));
    g2_part_open();
    t.destination = g2_part_surface(probe_vram_of(first), 64, 64, 64, SURFACE_8BPP);
    CHECK(t.destination == SLOT_RASTER);
    g2_part_add(&t);
    OK(g2_part_commit(0, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    CHECK(SLOT(SLOT_RASTER)[3] == SURFACE_8BPP);

    OK(g2_raw_begin());
    for (uint32_t slot = 3u; slot <= 31u; slot++) {
        CHECK(SLOT(slot)[3] == 0);
    }
    uint32_t vram = probe_vram_of(first);
    OK(g2_asset_free(first));
    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &second));
    CHECK(probe_vram_of(second) == vram);
    OK(probe_raw_surface(4u, 0, 1024u, 768u, RASTER_BACK));
    OK(probe_raw_fill(45u, 4u, 4u, 4u, 0));
    OK(probe_raw_list(list, 1u));
    OK(g2_raw_commit(CONS32_G2_RAW_REPEAT, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    OK(g2_asset_upload(second, 0, bytes, 64, &done));
    OK(g2_raw_end());
    OK(g2_asset_free(second));
    return 0;
}

/* A list that names `asset` with a frame of about 930,000 edges: a full raster fill, a 128-row
 * band and a small fill of the asset. */
static int32_t long_list(uint32_t asset)
{
    static const uint32_t list[3] = {42u, 43u, 41u};

    OK(probe_raw_surface(SLOT_RASTER, 0, 1024u, 768u, RASTER_BACK));
    OK(probe_raw_surface(SLOT_ASSET, probe_vram_of(asset), 64u, 64u, SURFACE_8BPP));
    OK(probe_raw_fill(42u, SLOT_RASTER, 1024u, 768u, 0));
    OK(probe_raw_fill(43u, SLOT_RASTER, 1024u, 128u, 0));
    OK(probe_raw_fill(41u, SLOT_ASSET, 4u, 4u, 9u));
    OK(probe_raw_list(list, 3u));
    return 0;
}

/* A list naming `first` committed with `flags` and started, then one naming `second` committed
 * while the first's frame runs: `first` cannot be freed until the second list is published. */
static int32_t replaced(uint32_t flags)
{
    uint32_t first = 0, second = 0, fence = 0;

    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &first));
    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &second));
    CHECK(long_list(first) == 0);
    OK(g2_raw_commit(flags, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    CHECK(long_list(second) == 0);
    OK(g2_raw_commit(0, &fence));
    CHECK(g2_asset_free(first) == CONS32_DEVICE_BUSY);
    CHECK(g2_asset_free(second) == CONS32_DEVICE_BUSY);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    OK(g2_asset_free(first));
    OK(g2_asset_free(second));
    return 0;
}

/* raw_prior: the list a commit replaces still holds its assets, REPEAT then ONCE and ONCE then
 * ONCE. */
int32_t probe_raw_prior(void)
{
    CHECK(replaced(CONS32_G2_RAW_REPEAT) == 0);
    CHECK(replaced(0) == 0);
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
