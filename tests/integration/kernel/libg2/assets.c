/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

/* LIBG2's assets (spec/abi/libg2-v1.md#assets), as the boot session of a V2 machine with the
 * oracle sizes. The tests run in one session, each on an empty heap. The last, upload_and_read,
 * leaves 4,100 bytes in the asset at 800000, which the host reads from VRAM in a snapshot
 * (libg2.sh), and the probe then parks: a second run would open no session. */

#define UPLOAD_REFUSALS GFX_REGISTER(0x334u)
#define UPLOAD_DEST GFX_REGISTER(0x340u)
#define UPLOAD_LENGTH GFX_REGISTER(0x344u)
#define HEAP 0x800000u
#define HEAP_BYTES 8388608u
#define PAGE 65536u
#define CHUNKED_BYTES 4100u /* four chunks of 1,024 bytes and one of 4 */
#define HANDLES 32u
#define OP_FILL 0x35u
#define RASTER 1u
#define SURFACE_8BPP 0x80000003u /* VALID, VRAM, 8 bpp */
#define FOREVER 0xffffffffu

/* The library's lost mark, exported for the probes by build/libg2-core.o only. */
void g2_assets_lose(void);

static uint8_t image[CHUNKED_BYTES + 4u];

/* Byte i of the image is 3 + 7 i + floor(i / 256), modulo 256, as libg2.sh computes it. */
static void paint(uint32_t seed)
{
    for (uint32_t i = 0; i < sizeof(image); i++) {
        image[i] = (uint8_t)(seed + i * 7u + (i >> 8));
    }
}

static uint32_t heap_free(void)
{
    Cons32G2Caps caps;

    return g2_caps(&caps) == CONS32_DEVICE_OK ? caps.asset_free : 0u;
}

static uint32_t vram_of(uint32_t asset)
{
    Cons32G2Asset info;

    return g2_asset_info(asset, &info) == CONS32_DEVICE_OK ? info.vram : 0u;
}

/* asset_heap: sizes, first fit, the 32 handles and their generations (ruling L17). */
static int32_t asset_heap(void)
{
    uint32_t first = 0, second = 0, small = 0, handles[HANDLES];

    CHECK(heap_free() == HEAP_BYTES);
    CHECK(g2_asset_alloc(0, 0, &first) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_alloc(4, 2u, &first) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_alloc(HEAP_BYTES + 4u, 0, &first) == CONS32_DEVICE_NO_SPACE);
    CHECK(g2_asset_alloc(FOREVER, 0, &first) == CONS32_DEVICE_NO_SPACE);
    OK(g2_asset_alloc(6, 0, &small));
    CHECK(heap_free() == HEAP_BYTES - 8u);
    OK(g2_asset_free(small));
    OK(g2_asset_alloc(PAGE, 0, &first));
    OK(g2_asset_alloc(PAGE, 0, &second));
    CHECK(vram_of(first) == HEAP && vram_of(second) == HEAP + PAGE);
    OK(g2_asset_free(first));
    OK(g2_asset_free(second));
    CHECK(heap_free() == HEAP_BYTES);
    for (uint32_t i = 0; i < HANDLES; i++) {
        OK(g2_asset_alloc(4, 0, &handles[i]));
    }
    CHECK(g2_asset_alloc(4, 0, &first) == CONS32_DEVICE_NO_SPACE);
    for (uint32_t i = 0; i < HANDLES; i++) {
        OK(g2_asset_free(handles[i]));
    }
    CHECK(g2_asset_free(handles[0]) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_upload(small, 0, image, 4, NULL) == CONS32_DEVICE_INVALID);
    OK(g2_asset_alloc(4, 0, &first));
    CHECK(first != handles[0] && vram_of(first) == HEAP && heap_free() == HEAP_BYTES - 4u);
    OK(g2_asset_free(first));
    return 0;
}

/* asset_page: a page asset starts and ends on 64 KiB upload pages. */
static int32_t asset_page(void)
{
    uint32_t small = 0, paged = 0, next = 0;

    OK(g2_asset_alloc(100, 0, &small));
    OK(g2_asset_alloc(100, CONS32_G2_ASSET_PAGE, &paged));
    CHECK(vram_of(paged) == HEAP + PAGE && heap_free() == HEAP_BYTES - 100u - PAGE);
    OK(g2_asset_alloc(4, 0, &next));
    CHECK(vram_of(next) == HEAP + 100u);
    OK(g2_asset_free(small));
    OK(g2_asset_free(paged));
    OK(g2_asset_free(next));
    CHECK(heap_free() == HEAP_BYTES);
    return 0;
}

/* surface_rules: a surface lies inside its asset, 1 bpp or 8 bpp; info gives what was set. */
static int32_t surface_rules(void)
{
    uint32_t asset = 0;
    Cons32G2Asset info;

    OK(g2_asset_alloc(4096, 0, &asset));
    OK(g2_asset_info(asset, &info));
    CHECK(info.vram == HEAP && info.bytes == 4096u && info.width == 0 && info.lost == 0);
    CHECK(g2_asset_surface(asset, 64, 65, 64, CONS32_G2_8BPP) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_surface(asset, 64, 64, 63, CONS32_G2_8BPP) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_surface(asset, 64, 64, 64, 4u) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_surface(asset, 0, 64, 64, CONS32_G2_8BPP) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_surface(asset, 64, 2, FOREVER, CONS32_G2_8BPP) == CONS32_DEVICE_INVALID);
    OK(g2_asset_surface(asset, 60, 64, 64, CONS32_G2_8BPP));
    OK(g2_asset_info(asset, &info));
    CHECK(info.width == 60u && info.height == 64u && info.stride == 64u && info.format == 8u);
    OK(g2_asset_surface(asset, 512, 64, 64, CONS32_G2_1BPP));
    CHECK(g2_asset_surface(asset, 513, 64, 64, CONS32_G2_1BPP) == CONS32_DEVICE_INVALID);
    OK(g2_asset_info(asset, &info));
    CHECK(info.width == 512u && info.format == 1u);
    OK(g2_asset_free(asset));
    CHECK(g2_asset_info(asset, &info) == CONS32_DEVICE_INVALID);
    return 0;
}

/* A frame of about 930,000 edges that names `asset`, a 64 x 64 8 bpp surface, with a small fill
 * of it beside two raster fills. */
static Cons32DeviceStatus naming_part(uint32_t asset, uint32_t *fence)
{
    ProbeTransfer t = {OP_FILL, 0, RASTER, 0, 0, 1024u | 768u << 16, 7u, 0, 0};

    OK(g2_slot_wait(true));
    g2_part_open();
    g2_part_add(&t);
    t.size = 1024u | 128u << 16;
    g2_part_add(&t);
    t.destination = g2_part_surface(vram_of(asset), 64, 64, 64, SURFACE_8BPP);
    t.size = 4u | 4u << 16;
    CHECK(t.destination != 0);
    g2_part_add(&t);
    return g2_part_commit(1u, fence);
}

/* upload_lock: an upload to the asset of the frame in flight waits for its publication, or is
 * BUSY with interrupts off; one to a page asset is not held up. free_busy: the asset of a
 * committed, unpublished frame cannot be freed until the publication. */
static int32_t upload_lock(void)
{
    uint32_t named = 0, paged = 0, fence = 0, done = 1;

    paint(5);
    OK(g2_asset_alloc(4096, 0, &named));
    OK(g2_asset_alloc(1024, CONS32_G2_ASSET_PAGE, &paged));
    CHECK(vram_of(paged) == HEAP + PAGE);
    OK(naming_part(named, &fence));
    OK(g2_asset_upload(paged, 0, image, 1024, &done));
    CHECK(done == 1024u && g2_frame_wait(fence, CONS32_G2_PUBLISHED, 0) == CONS32_DEVICE_PENDING);
    CHECK(g2_asset_free(named) == CONS32_DEVICE_BUSY);
    __builtin_di();
    Cons32DeviceStatus busy = g2_asset_upload(named, 0, image, 1024, &done);
    __builtin_ei();
    CHECK(busy == CONS32_DEVICE_BUSY && done == 0);
    OK(g2_asset_upload(named, 0, image, 2048, &done));
    CHECK(done == 2048u && *UPLOAD_REFUSALS > 0);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, 0));
    OK(g2_asset_free(named));
    OK(g2_asset_free(paged));
    return 0;
}

/* One guarded upload of five chunks whose spans fail from the third on. */
static int32_t refused_third(uint32_t asset, const uint8_t *bytes)
{
    uint32_t done = 0;
    uint32_t refusals = *UPLOAD_REFUSALS;

    g2_probe_fail_from(3u);
    Cons32DeviceStatus status = g2_asset_upload(asset, 0, bytes, CHUNKED_BYTES, &done);
    uint32_t spans = g2_probe_spans();
    g2_probe_fail_from(0);
    CHECK(status == CONS32_DEVICE_CONFLICT && done == 2048u && spans == 3u);
    CHECK(*UPLOAD_DEST == HEAP + 1024u && *UPLOAD_LENGTH == 1024u);
    CHECK(*UPLOAD_REFUSALS == refusals);
    return 0;
}

/* upload_guard: the chunks after a failed span are not opened, for a source a block store reads
 * in place and for an unaligned one that goes through the packer. */
static int32_t upload_guard(void)
{
    uint32_t asset = 0;

    OK(g2_asset_alloc(CHUNKED_BYTES, 0, &asset));
    CHECK(refused_third(asset, image) == 0);
    CHECK(refused_third(asset, image + 2) == 0);
    OK(g2_asset_free(asset));
    return 0;
}

/* upload_and_read: 4,100 bytes in five chunks; bad offsets, lengths and ranges write nothing;
 * the lost mark clears at the next upload. The bytes stay for the host. */
static int32_t upload_and_read(void)
{
    uint32_t asset = 0, done = 0;
    Cons32G2Asset info;

    paint(3);
    OK(g2_asset_alloc(CHUNKED_BYTES, 0, &asset));
    CHECK(vram_of(asset) == HEAP);
    g2_assets_lose();
    OK(g2_asset_info(asset, &info));
    CHECK(info.lost == 1u);
    OK(g2_asset_upload(asset, 0, image, CHUNKED_BYTES, &done));
    CHECK(done == CHUNKED_BYTES && *UPLOAD_DEST == HEAP + 4096u && *UPLOAD_LENGTH == 4u);
    OK(g2_asset_info(asset, &info));
    CHECK(info.lost == 0);
    paint(9);
    CHECK(g2_asset_upload(asset, 2, image, 4, &done) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_upload(asset, 0, image, 6, &done) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_upload(asset, 4096, image, 8, &done) == CONS32_DEVICE_INVALID);
    CHECK(g2_asset_upload(asset, FOREVER - 3u, image, 8, &done) == CONS32_DEVICE_INVALID);
    CHECK(*UPLOAD_DEST == HEAP + 4096u && *UPLOAD_LENGTH == 4u);
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {asset_heap, asset_page, surface_rules, upload_lock,
                                             upload_guard, upload_and_read};
    int32_t result = 0;
    uint32_t test = 0;

    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK) {
        result = -1;
    }
    for (; result == 0 && test < sizeof(tests) / sizeof(tests[0]); test++) {
        result = tests[test]();
    }
    if (result != 0) {
        Print("LIBG2 asset test %u check %d\n", test - 1u, result);
    } else {
        Print("LIBG2 asset checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
