/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's sessions (spec/abi/libg2-v1.md#sessions). The program reads SYSTEM_FEATURES: on a V1
 * machine it runs probe_v1, and on a V2 machine with the oracle sizes the test its argument
 * names: none for open_close, "640" for open_640 and "irq" for close_irq_off. Each run is a
 * program of its own, since the graphics claim stays the task's until it ends. The default run
 * is the machine's first graphics program, so the device counters start at zero. */

typedef uint32_t (*EpochFn)(void);

void probe_display_read(uint32_t *words)
{
    words[0] = *CONS32_MODE;
    words[1] = *CONS32_VIDEO_RASTER;
    words[2] = *CONS32_PRESENT_CONTROL;
    words[3] = *CONS32_PRESENT_ORIGIN;
    words[4] = *CONS32_PRESENT_CLIP_ORIGIN;
    words[5] = *CONS32_PRESENT_CLIP_SIZE;
    words[6] = *CONS32_PRESENT_KEY;
}

int32_t probe_display_is(const uint32_t *expected)
{
    uint32_t now[DISPLAY_WORDS];

    probe_display_read(now);
    for (uint32_t i = 0; i < DISPLAY_WORDS; i++) {
        CHECK(now[i] == expected[i]);
    }
    return 0;
}

/* After a close: the device stopped and idle, and no call has a session. */
static int32_t closed(void)
{
    Cons32G2Caps caps;

    CHECK((*GFX_CONTROL & 1u) != 0 && (*GFX_STATUS & 3u) == 0);
    CHECK(g2_caps(&caps) == CONS32_DEVICE_INVALID && g2_close() == CONS32_DEVICE_INVALID);
    return 0;
}

/* The oracle sizes, the empty heap, a pass's transfers and the epoch the open recorded: the
 * kernel's GraphicsEpoch, or 0 on a kernel without it (plan ruling N6). */
static int32_t caps_v2(void)
{
    uint32_t words[9] = {9, 9, 9, 9, 9, 9, 9, 9, 9};
    Cons32G2Caps *caps = (Cons32G2Caps *)words;
    EpochFn epoch = (EpochFn)SymLookup("GraphicsEpoch");

    OK(g2_caps(caps));
    CHECK(caps->version == 1u && caps->tram_input == 524288u && caps->tram_map == 65536u);
    CHECK(caps->tram_output == 32768u && caps->vram == 16777216u);
    CHECK(caps->asset_free == 8388608u && caps->pass_transfers == 223u);
    CHECK(caps->epoch == (epoch != NULL ? epoch() : 0u) && words[8] == 9u);
    CHECK(g2_caps(NULL) == CONS32_DEVICE_INVALID);
    CHECK(g2_caps((Cons32G2Caps *)((uint8_t *)words + 2)) == CONS32_DEVICE_INVALID);
    return 0;
}

/* The bind frame's working set: the frame descriptor names the raster pair `first`/`second` and
 * the scene pair, both valid and neither flipped; slots 1 and 2 are the raster's two surfaces;
 * the owner gate is armed with its stamp. */
static int32_t bound(uint32_t first, uint32_t second, uint32_t width, uint32_t height)
{
    CHECK(SLOT(0)[0] == first && SLOT(0)[1] == second && SLOT(0)[2] == 0x00180000u);
    CHECK(SLOT(0)[3] == 0x001CB000u && SLOT(0)[4] == 0x01E00280u && SLOT(0)[5] == 3u);
    CHECK(SLOT(1)[0] == 0 && SLOT(1)[1] == (width | height << 16) && SLOT(1)[2] == width);
    CHECK(SLOT(1)[3] == 0x80001003u && SLOT(2)[1] == SLOT(1)[1] && SLOT(2)[3] == 0x80003003u);
    for (uint32_t slot = 3; slot < 16u; slot++) {
        CHECK(SLOT(slot)[3] == 0);
    }
    CHECK(LIST[0] == FENCE && LIST[1] == JUMP_512 && LIST[1023] == 0);
    return 0;
}

/* open_close: the open publishes one empty frame, the second open of the program is busy, and
 * the close leaves the device stopped and idle with the display as the program found it. */
static int32_t open_close(void)
{
    uint32_t found[DISPLAY_WORDS], before[DISPLAY_WORDS];

    probe_display_read(found);
    *CONS32_PRESENT_ORIGIN = 0x00030005u;
    *CONS32_PRESENT_CLIP_ORIGIN = 0x00020001u;
    *CONS32_PRESENT_CLIP_SIZE = 0x00C80140u;
    *CONS32_PRESENT_KEY = 7u;
    probe_display_read(before);
    CHECK(*FRAME_PUBLISHED == 0 && *COMMIT_SEQ == 0 && closed() == 0);

    CHECK(g2_open(CONS32_G2_1024, CONS32_G2_TEXT_OVERLAY) == CONS32_DEVICE_INVALID);
    CHECK(g2_open(2u, 0) == CONS32_DEVICE_INVALID && *COMMIT_SEQ == 0);
    OK(g2_open(CONS32_G2_1024, 0));
    CHECK(*FRAME_PUBLISHED == 1u && *FRAME_STARTED == 1u && *COMMIT_SEQ == 1u);
    CHECK(*CONS32_VIDEO_RASTER == 1u && *CONS32_MODE == 0 && *CONS32_PRESENT_CONTROL == 0);
    CHECK(*GLYPH_CONTROL == 0 && (*GFX_CONTROL & 3u) == 3u);
    CHECK(bound(0, 0x000C0000u, 1024u, 768u) == 0 && caps_v2() == 0);
    CHECK(g2_open(CONS32_G2_1024, 0) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == 1u);
    gfx_checkpoint(1);

    OK(g2_close());
    CHECK(probe_display_is(before) == 0 && closed() == 0 && *FRAME_PUBLISHED == 1u);
    CHECK(g2_open(CONS32_G2_640, 0) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == 1u);

    *CONS32_PRESENT_ORIGIN = found[3];
    *CONS32_PRESENT_CLIP_ORIGIN = found[4];
    *CONS32_PRESENT_CLIP_SIZE = found[5];
    *CONS32_PRESENT_KEY = found[6];
    return 0;
}

/* open_640: the 640 raster pair, with the text overlay's MODE. */
static int32_t open_640(void)
{
    uint32_t before[DISPLAY_WORDS];

    probe_display_read(before);
    OK(g2_open(CONS32_G2_640, CONS32_G2_TEXT_OVERLAY));
    CHECK(*CONS32_VIDEO_RASTER == 0 && *CONS32_MODE == 2u);
    CHECK(bound(0x00220000u, 0x002E0000u, 640u, 480u) == 0);
    gfx_checkpoint(2);
    OK(g2_close());
    CHECK(probe_display_is(before) == 0 && closed() == 0);
    return 0;
}

/* close_irq_off: with interrupts off and a frame committed and unpublished the close is busy and
 * the session stays open; with them on it waits for the frame. */
static int32_t close_irq_off(void)
{
    uint32_t before[DISPLAY_WORDS], stamp = 0;
    Cons32G2Caps caps;

    probe_display_read(before);
    OK(g2_open(CONS32_G2_1024, 0));
    uint32_t published = *FRAME_PUBLISHED;
    __builtin_di();
    Cons32DeviceStatus committed = g2_commit(0, 0, &stamp);
    Cons32DeviceStatus busy = g2_close();
    uint32_t unpublished = *FRAME_PUBLISHED;
    uint32_t control = *GFX_CONTROL;
    __builtin_ei();
    CHECK(committed == CONS32_DEVICE_OK && busy == CONS32_DEVICE_BUSY && unpublished == published);
    CHECK(stamp == *COMMIT_SEQ && control == 2u);
    OK(g2_caps(&caps));
    OK(g2_close());
    CHECK(*FRAME_PUBLISHED == published + 1u);
    CHECK(probe_display_is(before) == 0 && closed() == 0);
    return 0;
}

int32_t main(int argc, char **argv)
{
    int32_t result;
    const char *name = argc > 1 ? argv[1] : "";

    if ((*CONS32_SYSTEM_FEATURES & SYSTEM_V2) == 0) {
        result = probe_v1();
    } else if (strcmp(name, "640") == 0) {
        result = open_640();
    } else if (strcmp(name, "irq") == 0) {
        result = close_irq_off();
    } else {
        result = open_close();
    }
    if (result) {
        Print("LIBG2 session check %d\n", result);
        return 1;
    }
    Print("LIBG2 session checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
