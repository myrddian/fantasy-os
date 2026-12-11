/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "session.h"

/* Raster text under the V2 driver (Graphics V2 Stage 7, Task 6): what a call records in the
 * working set, the step form, a step that finds the upload window busy, and where its image is
 * staged. The identity program text.c compares the pixels. A FILL is command 35 and an EXPAND
 * 36; the owner's transfers take slots from 192 (C0) and its surfaces slots from 3. */

#define UPLOAD_REFUSALS GFX_REGISTER(0x334u)
#define UPLOAD_DEST GFX_REGISTER(0x340u)
#define UPLOAD_LENGTH GFX_REGISTER(0x344u)
#define UPLOAD_CONTROL GFX_REGISTER(0x348u)
#define UPLOAD_OPEN 1u
#define UPLOAD_ABORT 2u
#define ASSETS 0x00800000u /* the asset heap, which no frame of the driver's names */
#define STAGING 0x00400000u
#define BITS_SURFACE 0x80000000u /* VALID, VRAM, 1 bpp, no display role */
#define ROWS 16u

static const uint8_t glyphs[5] = {'T', 'e', 'x', 't', '!'};
static uint8_t line[128];

/* One EXPAND from a 1-bit image of 4 x ceil(n / 4) bytes a row in raster staging. In replace the
 * EXPAND carries the background. In a logic mode a FILL of the clipped box comes first and the
 * EXPAND is transparent, on the window surface of the clip. */
static int32_t records(void)
{
    uint32_t refusals = *UPLOAD_REFUSALS;

    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_fill(0, 0, 640, 480, 1));
    OK(gfx_text(16, 32, glyphs, 5, 9, 6));
    CHECK(LIST[2] == 0x360000C1u && SLOT(193)[0] == 3u && SLOT(193)[1] == 1u);
    CHECK(SLOT(193)[2] == 0 && SLOT(193)[3] == ((32u << 16) | 16u));
    CHECK(SLOT(193)[6] == ((ROWS << 16) | 40u) && SLOT(193)[7] == 9u);
    CHECK(SLOT(193)[8] == CONS32_BLIT_BACKGROUND(6u));
    CHECK(SLOT(3)[0] == STAGING && SLOT(3)[1] == ((ROWS << 16) | 40u) && SLOT(3)[2] == 8u);
    CHECK(SLOT(3)[3] == BITS_SURFACE);

    OK(gfx_blit_mode(CONS32_GFX_XOR));
    OK(gfx_clip(20, 40, 100, 10));
    OK(gfx_text(16, 32, glyphs, 5, 9, 6));
    CHECK(LIST[3] == 0x350000C2u && SLOT(194)[1] == 1u && SLOT(194)[3] == ((40u << 16) | 20u));
    CHECK(SLOT(194)[6] == ((8u << 16) | 36u) && SLOT(194)[7] == 6u && SLOT(194)[8] == 1u);
    CHECK(LIST[4] == 0x360000C3u && SLOT(195)[0] == 4u && SLOT(195)[1] == 5u);
    CHECK(SLOT(195)[3] == 0xFFF8FFFCu && SLOT(195)[7] == 9u);
    CHECK(SLOT(195)[8] == (1u | CONS32_BLIT_TRANSPARENT));
    CHECK(SLOT(4)[0] == STAGING + 8u * ROWS && SLOT(4)[3] == BITS_SURFACE);
    CHECK(SLOT(5)[0] == 40u * 640u + 20u && SLOT(5)[1] == ((10u << 16) | 100u));
    OK(gfx_text(16, 32, glyphs, 5, 9, CONS32_GFX_TRANSPARENT));
    CHECK(LIST[5] == 0x360000C4u && SLOT(196)[8] == (1u | CONS32_BLIT_TRANSPARENT));
    OK(gfx_blit_mode(CONS32_GFX_REPLACE));
    OK(gfx_clip(0, 0, 640, 480));

    /* The longest string: 128 bytes a row, two chunks of 1,024 bytes. Three glyphs: 4 bytes. */
    OK(gfx_text(-8, 100, line, 128, 3, CONS32_GFX_TRANSPARENT));
    CHECK(LIST[6] == 0x360000C5u && SLOT(197)[3] == ((100u << 16) | 0xFFF8u));
    CHECK(SLOT(197)[6] == ((ROWS << 16) | 1024u) && SLOT(197)[8] == CONS32_BLIT_TRANSPARENT);
    uint32_t wide = SLOT(197)[0];
    CHECK(SLOT(wide)[0] == STAGING + 3u * 8u * ROWS && SLOT(wide)[2] == 128u);
    OK(gfx_text(0, 120, line, 3, 3, 4));
    CHECK(SLOT(SLOT(198)[0])[0] == STAGING + 3u * 8u * ROWS + 128u * ROWS);
    CHECK(SLOT(SLOT(198)[0])[1] == ((ROWS << 16) | 24u) && SLOT(SLOT(198)[0])[2] == 4u);
    CHECK(*UPLOAD_REFUSALS == refusals);
    OK(gfx_close());
    return 0;
}

/* Steps an operation that takes no more input to its end, a frame at a time. */
static int32_t finish_steps(void)
{
    for (uint32_t i = 0; i < 600u; i++) {
        int32_t status = gfx_step(NULL, 0, NULL);
        if (status != CONS32_DEVICE_PENDING) {
            return status;
        }
        WaitFrame();
    }
    return CONS32_DEVICE_PENDING;
}

/* The step form takes a glyph a step and records the string with the last. While the earlier
 * flush has not started, the last step asks for more steps, which take no glyph. A cancel before
 * the last glyph draws nothing. With interrupts off gfx_text records at once when the batch has
 * room. */
static int32_t steps(void)
{
    Cons32GfxProgress next;
    uint32_t fence = 0;

    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_pixel(0, 0, 1));
    CHECK(gfx_text_begin(8, 8, 3, 5, 6) == CONS32_DEVICE_PENDING);
    CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING && next.offset == 0 && next.length == 1u);
    CHECK(gfx_step(glyphs, 0, NULL) == CONS32_DEVICE_INVALID);
    CHECK(gfx_step(glyphs, 1, NULL) == CONS32_DEVICE_PENDING);
    CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING && next.offset == 1u && next.length == 1u);
    CHECK(gfx_text(0, 0, glyphs, 1, 1, 2) == CONS32_DEVICE_BUSY);
    OK(gfx_cancel());
    CHECK(gfx_step(glyphs, 1, NULL) == CONS32_DEVICE_INVALID);
    OK(gfx_pixel(1, 0, 2));
    CHECK(LIST[2] == 0x350000C1u && SLOT(193)[7] == 2u);

    OK(gfx_flush(0, &fence));
    uint32_t seq = *COMMIT_SEQ;
    CHECK(gfx_text_begin(8, 8, 2, 5, 6) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(glyphs, 1, NULL) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(glyphs + 1, 1, NULL) == CONS32_DEVICE_PENDING && !gfx2_started(fence));
    CHECK(gfx_progress(&next) == CONS32_DEVICE_PENDING && next.length == 0);
    CHECK(next.wait == CONS32_GFX_WAIT_FRAME || next.wait == CONS32_GFX_WAIT_NONE);
    CHECK(finish_steps() == CONS32_DEVICE_OK && gfx2_started(fence) && *COMMIT_SEQ == seq);
    CHECK(LIST[1] == 0x360000C0u && SLOT(192)[6] == ((ROWS << 16) | 16u) && SLOT(192)[7] == 5u);
    /* The batch before this one staged nothing, so its image is at the start of staging. */
    CHECK(SLOT(SLOT(192)[0])[0] == STAGING && SLOT(SLOT(192)[0])[2] == 4u);

    __builtin_di();
    int32_t masked = gfx_text(8, 40, line, 128, 7, 8);
    __builtin_ei();
    CHECK(masked == CONS32_DEVICE_OK && LIST[2] == 0x360000C1u && *COMMIT_SEQ == seq);
    OK(gfx_close());
    return 0;
}

/* The last step of a stepped string while the upload window is busy: the batch is open and has
 * room, the image has its staging, and the upload's OPEN is refused, so the step asks for
 * another and records nothing. The steps after it take no glyph and send the image again, to
 * the same extent, which the next string's image follows. The window is busy with an upload
 * that the probe opens itself, to the asset heap, and aborts: an OPEN is then refused for as
 * long as the probe likes, where a commit's copy window would end 5,120 edges after it began,
 * before the step reaches its OPEN. */
static int32_t busy_window(void)
{
    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    OK(gfx_pixel(0, 0, 1));
    CHECK(gfx_text_begin(8, 8, 2, 5, 6) == CONS32_DEVICE_PENDING);
    CHECK(gfx_step(glyphs, 1, NULL) == CONS32_DEVICE_PENDING);
    uint32_t refusals = *UPLOAD_REFUSALS;
    uint32_t seq = *COMMIT_SEQ;
    LIST[2] = JUMP_512;
    *UPLOAD_DEST = ASSETS;
    *UPLOAD_LENGTH = 4u;
    *UPLOAD_CONTROL = UPLOAD_OPEN;
    CHECK(gfx_step(glyphs + 1, 1, NULL) == CONS32_DEVICE_PENDING);
    CHECK(*UPLOAD_REFUSALS == refusals + 1u && LIST[2] == JUMP_512);
    CHECK(gfx_step(NULL, 0, NULL) == CONS32_DEVICE_PENDING);
    CHECK(*UPLOAD_REFUSALS == refusals + 2u && LIST[2] == JUMP_512);
    *UPLOAD_CONTROL = UPLOAD_ABORT;
    CHECK(finish_steps() == CONS32_DEVICE_OK && *COMMIT_SEQ == seq);
    CHECK(*UPLOAD_REFUSALS == refusals + 2u);
    CHECK(LIST[2] == 0x360000C1u && SLOT(193)[6] == ((ROWS << 16) | 16u));
    CHECK(SLOT(SLOT(193)[0])[0] == STAGING && SLOT(SLOT(193)[0])[2] == 4u);
    OK(gfx_text(0, 40, glyphs, 3, 1, 2));
    CHECK(LIST[3] == 0x360000C2u && SLOT(SLOT(194)[0])[0] == STAGING + 4u * ROWS);
    OK(gfx_close());
    return 0;
}

/* A batch stages beside the run that the frame in flight locks, so text drawn while the earlier
 * frame runs is uploaded without a refusal. */
static int32_t staging(void)
{
    uint32_t fence = 0;

    OK(gfx_open(CONS32_GFX_BUFFERED_640, 0));
    uint32_t refusals = *UPLOAD_REFUSALS;
    OK(gfx_text(0, 0, line, 128, 1, 2));
    CHECK(SLOT(SLOT(192)[0])[0] == STAGING);
    OK(gfx_flush(0, &fence));
    OK(gfx_text(0, 16, line, 128, 1, 2));
    CHECK(SLOT(SLOT(192)[0])[0] == STAGING + 0x10000u);
    OK(gfx_flush(0, &fence));
    OK(gfx_text(0, 32, line, 128, 1, 2));
    OK(gfx_present(NULL));
    CHECK(*UPLOAD_REFUSALS == refusals);
    OK(gfx_text(0, 48, line, 5, 1, 2));
    CHECK(SLOT(SLOT(192)[0])[0] == STAGING);
    OK(gfx_close());
    return 0;
}

int32_t session_text(void)
{
    for (uint32_t i = 0; i < sizeof(line); i++) {
        line[i] = (uint8_t)(33u + i % 90u);
    }
    CHECK(records() == 0);
    CHECK(steps() == 0);
    int32_t result = busy_window();
    return result != 0 ? result : staging();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
