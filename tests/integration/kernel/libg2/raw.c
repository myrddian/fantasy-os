/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's raw list mode (spec/abi/libg2-v1.md#raw-list-mode), as the boot session of a V2
 * machine with the oracle sizes. raw_once flips a 16 x 16 fill of MARK onto the raster's front
 * page, and nothing flips it again, so the host finds it in the monitor's last frame
 * (libg2.sh). The probe then parks with the session open. "lessee" is the child that holds the
 * scene lease for raw_gates. */

#define PROGRAM "/BIN/TST/G2RAW"
#define COMMIT_REG GFX_REGISTER(0x30Cu)
#define UPLOAD_DEST GFX_REGISTER(0x340u)
#define UPLOAD_LENGTH GFX_REGISTER(0x344u)
#define UPLOAD_CONTROL GFX_REGISTER(0x348u)
#define UPLOAD_STATUS GFX_REGISTER(0x34Cu)
#define IRQ_PUBLISHED 0x400u
#define OP_FILL 0x35u
#define SIGNAL 0x41000000u
#define MARK 0x2Au
#define MARK_RGB 0x12AB34u
#define RASTER_BACK 0x80001003u /* VALID, VRAM, 8 bpp, display role 1 */
#define SURFACE_8BPP 0x80000003u
#define FOREVER 0xffffffffu
#define COMMIT_STATE() ((*GFX_STATUS >> 4) & 3u)
#define FRAME_STATE() (*GFX_STATUS & 3u)
#define VALIDATING 1u
#define PENDING_STATE 2u
#define RUNNING 1u
#define SLOT_RASTER 3u
#define SLOT_ASSET 5u

static uint8_t image[64];

uint32_t probe_vram_of(uint32_t asset)
{
    Cons32G2Asset info;

    return g2_asset_info(asset, &info) == CONS32_DEVICE_OK ? info.vram : 0u;
}

/* Descriptor slot `slot` as a surface. */
Cons32DeviceStatus probe_raw_surface(uint32_t slot, uint32_t base, uint32_t width,
                                     uint32_t height, uint32_t word3)
{
    uint32_t words[16];

    memset(words, 0, sizeof(words));
    words[0] = base;
    words[1] = width | height << 16;
    words[2] = width;
    words[3] = word3;
    return g2_raw_slot(slot, words);
}

/* Descriptor slot `slot` as a fill of `target` from (0, 0). */
Cons32DeviceStatus probe_raw_fill(uint32_t slot, uint32_t target, uint32_t width,
                                  uint32_t height, uint32_t color)
{
    uint32_t words[16];

    memset(words, 0, sizeof(words));
    words[1] = target;
    words[6] = width | height << 16;
    words[7] = color;
    return g2_raw_slot(slot, words);
}

/* A list of the fills in `slots`, closed by END. */
Cons32DeviceStatus probe_raw_list(const uint32_t *slots, uint32_t count)
{
    uint32_t words[4] = {0, 0, 0, 0};

    for (uint32_t i = 0; i < count; i++) {
        words[i] = OP_FILL << 24 | slots[i];
    }
    return g2_raw_words(0, words, count + 1u);
}

/* The PENDING span is finished: ONCE alone, or the frame has already started and set STOP. */
static bool span_closed(void)
{
    uint32_t control = *GFX_CONTROL & 3u;

    return control == 2u || (control == 3u && COMMIT_STATE() != PENDING_STATE);
}

/* raw_once: the list bank starts as END, ranges past it are refused, and a fill with the raster
 * flip runs once. */
static int32_t raw_once(void)
{
    static const uint32_t rgb = MARK_RGB;
    static const uint32_t once[1] = {40u};
    uint32_t words[2] = {1u, 2u};
    uint32_t fence = 0;

    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, MARK, &rgb, 1));
    OK(g2_raw_begin());
    CHECK(LIST[0] == 0 && LIST[1] == 0 && LIST[512] == 0 && LIST[1023] == 0);
    CHECK(g2_raw_words(1023u, words, 2u) == CONS32_DEVICE_INVALID && LIST[1023] == 0);
    CHECK(g2_raw_words(FOREVER, words, 2u) == CONS32_DEVICE_INVALID);
    CHECK(g2_raw_slot(0, words) == CONS32_DEVICE_INVALID);
    CHECK(g2_raw_slot(255u, words) == CONS32_DEVICE_INVALID);
    OK(probe_raw_surface(SLOT_RASTER, 0, 1024u, 768u, RASTER_BACK));
    OK(probe_raw_fill(40u, SLOT_RASTER, 16u, 16u, MARK));
    OK(probe_raw_list(once, 1u));
    uint32_t started = *FRAME_STARTED;
    OK(g2_raw_commit(CONS32_G2_RAW_FLIP_RASTER, &fence));
    CHECK(fence == *COMMIT_SEQ && span_closed());
    for (uint32_t blank = 0; blank < 60u; blank++) {
        WaitFrame();
    }
    CHECK(*FRAME_STARTED == started + 1u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, 0));
    return 0;
}

/* raw_repeat's every-blank check: each blank starts the list and publishes it. The kernel
 * enables source 10 and acknowledges it (kernel v9 §Interrupts), so PENDING bit 10 reads clear
 * and FRAME_PUBLISHED counts the publications. */
static int32_t every_blank(void)
{
    WaitFrame();
    uint32_t frame = *CONS32_VIDEO_FRAME;
    uint32_t started = *FRAME_STARTED;
    uint32_t published = *FRAME_PUBLISHED;

    for (uint32_t blank = 0; blank < 8u; blank++) {
        WaitFrame();
        CHECK((*CONS32_IRQ_PENDING & IRQ_PUBLISHED) == 0);
    }
    CHECK(*FRAME_STARTED - started == *CONS32_VIDEO_FRAME - frame);
    CHECK(*FRAME_PUBLISHED - published == *FRAME_STARTED - started);
    CHECK(*FRAME_STARTED - started >= 8u);
    return 0;
}

/* raw_refused, with the free-running list in force: it stays in force and keeps running. */
static int32_t raw_refused(uint32_t running, uint32_t cost)
{
    static const uint32_t bad = SIGNAL;
    uint32_t fence = 7u, code = 9u, index = 9u, refused_cost = 0;

    OK(g2_raw_words(0, &bad, 1u));
    CHECK(g2_raw_commit(0, &fence) == CONS32_DEVICE_INVALID && fence == 7u);
    OK(g2_raw_result(&code, &index, &refused_cost));
    CHECK(code == 1u && index == 0 && refused_cost == cost);
    CHECK((*GFX_CONTROL & 3u) == 0);
    WaitFrame();
    uint32_t started = *FRAME_STARTED;
    WaitFrame();
    WaitFrame();
    CHECK(*FRAME_STARTED == started + 2u && *FRAME_COMMIT == running);
    return 0;
}

/* raw_repeat: a free-running list starts every blank; its asset refuses uploads at once and
 * cannot be freed, a spare asset can; the stop leaves the device stopped and idle. */
static int32_t raw_repeat(void)
{
    static const uint32_t repeat[1] = {41u};
    uint32_t named = 0, spare = 0, fence = 0, done = 1, code = 9, index = 9, cost = 0;

    OK(g2_asset_alloc(4096, 0, &named));
    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &spare));
    OK(probe_raw_surface(SLOT_ASSET, probe_vram_of(named), 64u, 64u, SURFACE_8BPP));
    OK(probe_raw_fill(41u, SLOT_ASSET, 4u, 4u, 9u));
    OK(probe_raw_list(repeat, 1u));
    OK(g2_raw_commit(CONS32_G2_RAW_REPEAT, &fence));
    CHECK((*GFX_CONTROL & 3u) == 0);
    OK(g2_raw_result(&code, &index, &cost));
    CHECK(code == 0 && cost != 0);
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    CHECK(every_blank() == 0);

    WaitFrame();
    uint32_t frame = *CONS32_VIDEO_FRAME;
    CHECK(g2_asset_upload(named, 0, image, 64, &done) == CONS32_DEVICE_REFUSED && done == 0);
    CHECK(*CONS32_VIDEO_FRAME == frame);
    OK(g2_asset_upload(spare, 0, image, 64, &done));
    CHECK(done == 64u && g2_asset_free(named) == CONS32_DEVICE_BUSY);
    OK(g2_asset_free(spare));
    CHECK(raw_refused(fence, cost) == 0);
    CHECK(g2_asset_free(named) == CONS32_DEVICE_BUSY);

    OK(g2_raw_stop());
    CHECK(FRAME_STATE() == 0 && (*GFX_CONTROL & 1u) == 1u);
    OK(g2_asset_free(named));
    return 0;
}

/* The upload waits' bounds: a lock held by a pending commit that never starts (STOP set) ends
 * the upload with IO after 64 blanks; an upload window that stays open ends it BUSY. */
static int32_t upload_bounds(void)
{
    static const uint32_t locking[1] = {41u};
    uint32_t named = 0, other = 0, done = 1;

    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &named));
    OK(g2_asset_alloc(4096, CONS32_G2_ASSET_PAGE, &other));
    OK(probe_raw_surface(SLOT_ASSET, probe_vram_of(named), 64u, 64u, SURFACE_8BPP));
    OK(probe_raw_list(locking, 1u));
    *GFX_CONTROL = 3u;
    *COMMIT_REG = 1u;
    while (COMMIT_STATE() == VALIDATING) {
        TaskYield();
    }
    CHECK(COMMIT_STATE() == PENDING_STATE);
    uint32_t frame = *CONS32_VIDEO_FRAME;
    CHECK(g2_asset_upload(named, 0, image, 64, &done) == CONS32_DEVICE_IO && done == 0);
    CHECK(*CONS32_VIDEO_FRAME - frame >= 64u);
    *GFX_CONTROL = 2u;
    while (COMMIT_STATE() == PENDING_STATE || FRAME_STATE() != 0) {
        WaitFrame();
    }

    *UPLOAD_DEST = probe_vram_of(other);
    *UPLOAD_LENGTH = 4u;
    *UPLOAD_CONTROL = 1u;
    CHECK((*UPLOAD_STATUS & 3u) == 1u);
    CHECK(g2_asset_upload(named, 0, image, 64, &done) == CONS32_DEVICE_BUSY && done == 0);
    *UPLOAD_CONTROL = 2u;
    OK(g2_asset_upload(named, 0, image, 64, &done));
    OK(g2_asset_free(named));
    OK(g2_asset_free(other));
    return 0;
}

/* raw_irq_off: with interrupts off a commit polls its own copy window; another's open window is
 * BUSY and commits nothing; a stop with a frame running is BUSY. */
static int32_t raw_irq_off(void)
{
    static const uint32_t small[1] = {44u};
    static const uint32_t big[2] = {42u, 43u};
    uint32_t fence = 0, other = 7u;

    OK(probe_raw_fill(42u, SLOT_RASTER, 1024u, 768u, 0));
    OK(probe_raw_fill(43u, SLOT_RASTER, 1024u, 128u, 0));
    OK(probe_raw_fill(44u, SLOT_RASTER, 4u, 4u, 0));
    OK(probe_raw_list(small, 1u));
    __builtin_di();
    Cons32DeviceStatus quiet = g2_raw_commit(0, &fence);
    __builtin_ei();
    CHECK(quiet == CONS32_DEVICE_OK && fence == *COMMIT_SEQ && span_closed());
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));

    __builtin_di();
    *GFX_CONTROL = 3u;
    *COMMIT_REG = 1u;
    uint32_t sequence = *COMMIT_SEQ;
    Cons32DeviceStatus window = g2_raw_commit(0, &other);
    __builtin_ei();
    CHECK(window == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence && other == 7u);

    OK(probe_raw_list(big, 2u));
    OK(g2_raw_commit(0, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    __builtin_di();
    Cons32DeviceStatus running = g2_raw_stop();
    uint32_t state = FRAME_STATE();
    __builtin_ei();
    CHECK(running == CONS32_DEVICE_BUSY && state == RUNNING);
    OK(g2_raw_stop());
    CHECK(FRAME_STATE() == 0 && (*GFX_CONTROL & 1u) == 1u);
    return 0;
}

/* raw_gates: in raw mode a part is BUSY while the palette, caps and uploads work; after the end
 * a part commits and publishes; the raw mode is refused under a scene lease. */
static int32_t raw_gates(void)
{
    static const uint32_t rgb = 0x445566u;
    ProbeTransfer t = {OP_FILL, 0, 1u, 0, 0, 8u | 8u << 16, 7u, 0, 0};
    uint32_t fence = 0, asset = 0, done = 0;
    Cons32G2Caps caps;

    uint32_t sequence = *COMMIT_SEQ;
    g2_part_open();
    g2_part_add(&t);
    CHECK(g2_part_commit(0, &fence) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence);
    CHECK(g2_raw_begin() == CONS32_DEVICE_BUSY);
    OK(g2_palette_set(CONS32_G2_PALETTE_RASTER, 1u, &rgb, 1));
    OK(g2_caps(&caps));
    OK(g2_asset_alloc(64, 0, &asset));
    OK(g2_asset_upload(asset, 0, image, 64, &done));
    OK(g2_asset_free(asset));
    OK(probe_raw_surface(20u, 0x800000u, 64u, 64u, SURFACE_8BPP));

    OK(g2_raw_end());
    CHECK(LIST[0] == FENCE && LIST[1] == JUMP_512 && LIST[1023] == 0);
    CHECK(SLOT(SLOT_ASSET)[3] == 0 && SLOT(20u)[3] == 0);
    CHECK(g2_raw_stop() == CONS32_DEVICE_INVALID);
    g2_part_open();
    g2_part_add(&t);
    OK(g2_part_commit(0, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));

    int32_t child = TaskRunWith(PROGRAM, "lessee", TASK_INTERACTIVE, 0);
    uint32_t gate = LIST[0], first = LIST[1];
    CHECK(child > 0 && SceneLease(child) == 0);
    CHECK(g2_raw_begin() == CONS32_DEVICE_BUSY && LIST[0] == gate && LIST[1] == first);
    CHECK(TaskWait(child) == 0 && SceneLessee() == 0);
    return 0;
}

int32_t main(int argc, char **argv)
{
    static int32_t (*const tests[])(void) = {probe_raw_begin_withdraws, raw_once, raw_repeat,
                                             probe_raw_prior, upload_bounds, raw_irq_off,
                                             raw_gates};
    int32_t result = 0;
    uint32_t test = 0;

    if (argc > 1 && strcmp(argv[1], "lessee") == 0) {
        for (uint32_t blank = 0; blank < 20u; blank++) {
            WaitFrame();
        }
        return 0;
    }
    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK) {
        result = -1;
    }
    for (; result == 0 && test < sizeof(tests) / sizeof(tests[0]); test++) {
        result = tests[test]();
    }
    if (result != 0) {
        Print("LIBG2 raw test %u check %d\n", test - 1u, result);
    } else {
        Print("LIBG2 raw checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
