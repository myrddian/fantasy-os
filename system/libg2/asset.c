/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The asset heap (spec/abi/libg2-v1.md#assets): first fit over VRAM 800000 to VRAM_SIZE - 1,
 * word-aligned extents, 32 handles with a generation (Stage 7 ruling L17), as LIBGFX's bitmap
 * heap (system/libgfx/bitmap.c). It is the session's: it is emptied at the open and ends with
 * the session. Nothing here touches the device but the VRAM_SIZE parameter. */

#define HANDLE_SLOT_BITS 5u
#define HANDLE_GENERATION_MAX 0x7ffffffu
#define PAGE_MASK 0xffffu /* the 64 KiB upload pages (spec/devices/mmio-v14-upload.md) */

static G2Asset assets[G2_ASSET_LIMIT];
static uint32_t generation;

void g2_assets_reset(void)
{
    memset(assets, 0, sizeof(assets));
}

G2Asset *g2_asset_entry(uint32_t asset)
{
    G2Asset *entry = &assets[asset & (G2_ASSET_LIMIT - 1u)];

    return asset != 0 && entry->handle == asset ? entry : NULL;
}

static uint32_t heap_end(void)
{
    return *CONS32_GFX2_VRAM_SIZE;
}

uint32_t g2_assets_free(void)
{
    uint32_t taken = 0;

    for (uint32_t i = 0; i < G2_ASSET_LIMIT; i++) {
        if (assets[i].handle != 0) {
            taken += assets[i].taken;
        }
    }
    return heap_end() - G2_ASSET_BASE - taken;
}

/* The end of the live extent that overlaps [start, start + size) furthest, or start for none. */
static uint32_t overlap_end(uint32_t start, uint32_t size)
{
    uint32_t next = start;

    for (uint32_t i = 0; i < G2_ASSET_LIMIT; i++) {
        const G2Asset *entry = &assets[i];
        uint32_t end = entry->vram + entry->taken;
        if (entry->handle != 0 && start < end && entry->vram < start + size && end > next) {
            next = end;
        }
    }
    return next;
}

/* The lowest start, a multiple of mask + 1, where `size` bytes are free; 0 for none. */
static uint32_t first_fit(uint32_t size, uint32_t mask)
{
    uint32_t start = G2_ASSET_BASE;
    uint32_t end = heap_end();

    for (;;) {
        start = (start + mask) & ~mask;
        if (start > end || size > end - start) {
            return 0;
        }
        uint32_t next = overlap_end(start, size);
        if (next == start) {
            return start;
        }
        start = next;
    }
}

uint32_t g2_asset_take(uint32_t bytes, uint32_t flags)
{
    bool paged = (flags & CONS32_G2_ASSET_PAGE) != 0;
    uint32_t mask = paged ? PAGE_MASK : 3u;
    uint32_t slot = 0;

    if (bytes == 0 || bytes > heap_end() - G2_ASSET_BASE || generation == HANDLE_GENERATION_MAX) {
        return 0;
    }
    while (slot < G2_ASSET_LIMIT && assets[slot].handle != 0) {
        slot++;
    }
    uint32_t size = (bytes + mask) & ~mask;
    uint32_t start = slot < G2_ASSET_LIMIT ? first_fit(size, mask) : 0u;
    if (start == 0) {
        return 0;
    }
    G2Asset *entry = &assets[slot];
    memset(entry, 0, sizeof(*entry));
    entry->handle = (++generation << HANDLE_SLOT_BITS) | slot;
    entry->vram = start;
    entry->bytes = (bytes + 3u) & ~3u;
    entry->taken = size;
    return entry->handle;
}

/* No epoch test: an allocation works lent and lost (spec/abi/libg2-v1.md#holds-and-the-epoch). */
Cons32DeviceStatus g2_asset_alloc(uint32_t bytes, uint32_t flags, uint32_t *asset)
{
    if (!g2_state.open || g2_state.owner != TaskId()) {
        return CONS32_DEVICE_INVALID;
    }
    if (!g2_word_buffer(asset, sizeof(*asset)) || bytes == 0 || (flags & ~CONS32_G2_ASSET_PAGE)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t handle = g2_asset_take(bytes, flags);
    if (handle == 0) {
        return CONS32_DEVICE_NO_SPACE;
    }
    *asset = handle;
    return CONS32_DEVICE_OK;
}

/* An asset that a committed, unpublished frame names stays (v2_flight.c), and so does one that a
 * raw list in force names (raw.c): the frame may still read or write it. */
Cons32DeviceStatus g2_asset_free(uint32_t asset)
{
    Cons32DeviceStatus status = g2_access();
    uint32_t stamp;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    G2Asset *entry = g2_asset_entry(asset);
    if (entry == NULL) {
        return CONS32_DEVICE_INVALID;
    }
    if (gfx2_flight_names(entry->vram, &stamp) || g2_raw_names(entry->vram, entry->taken)) {
        return CONS32_DEVICE_BUSY;
    }
    entry->handle = 0;
    return CONS32_DEVICE_OK;
}

void g2_assets_lose(void)
{
    for (uint32_t i = 0; i < G2_ASSET_LIMIT; i++) {
        if (assets[i].handle != 0) {
            assets[i].lost = true;
        }
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
