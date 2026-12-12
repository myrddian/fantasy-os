/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's text commands and atlas (spec/abi/libg2-v1.md#text-commands), run as the boot session
 * against the debug build: atlas_limits, many_texts_one_surface, text_grows, two_copies,
 * untouched_glyphs_seen and text_irq_off. Uploads are read as the submit's text_bytes and the
 * device's UPLOAD_REFUSALS. The pixels are identity_text's (libg2-identity/text_g2.c). */

#define FOREVER 0xffffffffu
#define UPLOAD_REFUSALS GFX_REGISTER(0x334u)
#define UPLOAD_DEST GFX_REGISTER(0x340u)
#define UPLOAD_LENGTH GFX_REGISTER(0x344u)
#define UPLOAD_CONTROL GFX_REGISTER(0x348u)
#define UPLOAD_OPEN 1u
#define UPLOAD_ABORT 2u
#define TEXTS 100u
#define ROWS 16u

static Cons32G2Cmd cmds[TEXTS + 1u];
static Cons32G2List list;
static uint8_t glyphs[TEXTS][128];
static uint32_t snap[2][64 * 16 + 70];

static Cons32G2Cmd text_cmd(int16_t x, int16_t y, uint32_t index, int16_t count, int16_t capacity)
{
    Cons32G2Cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.op = CONS32_G2_OP_TEXT;
    cmd.x = x;
    cmd.y = y;
    cmd.color = 15u | 1u << 8 | CONS32_G2_OPAQUE;
    cmd.source = (uint32_t)glyphs[index];
    cmd.sx = count;
    cmd.sy = capacity;
    return cmd;
}

/* cmds[0 .. count - 1] as the list. */
static void link(uint32_t count)
{
    for (uint32_t i = 0; i + 1u < count; i++) {
        cmds[i].next = &cmds[i + 1u];
    }
    cmds[count - 1u].next = NULL;
    list.first = &cmds[0];
}

static int32_t submitted(uint32_t flags, Cons32G2Frame *frame)
{
    uint32_t fence;

    OK(g2_submit(&list, flags | CONS32_G2_FLIP, &fence));
    OK(g2_frame_status(frame));
    return 0;
}

static int32_t published(void)
{
    Cons32G2Frame frame;

    OK(g2_frame_status(&frame));
    OK(g2_frame_wait(frame.issued, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* A new atlas of `lines`, once the frames naming the old one are published. */
static int32_t atlas(uint32_t lines)
{
    CHECK(published() == 0);
    OK(g2_text_atlas(lines));
    return 0;
}

static int32_t refused(Cons32DeviceStatus status)
{
    uint32_t sequence = *COMMIT_SEQ;
    uint32_t fence = 0;

    CHECK(g2_submit(&list, CONS32_G2_FLIP, &fence) == status);
    CHECK(*COMMIT_SEQ == sequence && fence == 0);
    return 0;
}

/* atlas_limits: no atlas, the atlas's room, the capacity and the count. */
static int32_t atlas_limits(void)
{
    Cons32G2Frame frame;

    cmds[0] = text_cmd(0, 0, 0, 1, 8);
    link(1u);
    CHECK(refused(CONS32_DEVICE_NO_SPACE) == 0);
    CHECK(g2_text_atlas(0) == CONS32_DEVICE_INVALID);
    CHECK(g2_text_atlas(257u) == CONS32_DEVICE_INVALID);
    CHECK(atlas(32u) == 0);
    for (uint32_t i = 0; i < 33u; i++) {
        cmds[i] = text_cmd(0, (int16_t)(16u * (i % 48u)), i % TEXTS, 1, 128);
    }
    link(32u);
    CHECK(submitted(0, &frame) == 0 && frame.transfers == 32u);
    link(33u);
    CHECK(refused(CONS32_DEVICE_NO_SPACE) == 0);
    cmds[0] = text_cmd(0, 0, 0, 0, 0);
    link(1u);
    CHECK(refused(CONS32_DEVICE_INVALID) == 0);
    cmds[0].sy = 129;
    CHECK(refused(CONS32_DEVICE_INVALID) == 0);
    cmds[0].sy = 4;
    cmds[0].sx = 5;
    CHECK(refused(CONS32_DEVICE_INVALID) == 0);
    cmds[0].sx = 4;
    CHECK(atlas(32u) == 0 && submitted(0, &frame) == 0);
    cmds[0].sy = 8; /* a capacity raised after the first submit */
    CHECK(refused(CONS32_DEVICE_INVALID) == 0);
    return 0;
}

/* many_texts_one_surface: 100 text commands of capacity 8 in one pass, one surface. */
static int32_t many_texts(void)
{
    Cons32G2Measure m;
    Cons32G2Frame frame;

    CHECK(atlas(32u) == 0);
    for (uint32_t i = 0; i < TEXTS; i++) {
        cmds[i] = text_cmd((int16_t)(64u * (i % 16u)), (int16_t)(20u * (i / 16u)), i, 8, 8);
    }
    link(TEXTS);
    OK(g2_list_measure(&list, &m));
    CHECK(m.passes == 1u && m.transfers == TEXTS);
    CHECK(submitted(0, &frame) == 0 && frame.passes == 1u && frame.transfers == TEXTS);
    CHECK(frame.text_bytes == TEXTS * 8u * ROWS);
    return 0;
}

/* text_grows: one command of capacity 64 grows from 0 to 64 glyphs over 65 submits, published
 * on 65 blanks in a row, uploading its place once a submit after the first two. */
static int32_t text_grows(void)
{
    Cons32G2Frame frame;

    CHECK(atlas(4u) == 0);
    cmds[0] = text_cmd(40, 400, 0, 0, 64);
    link(1u);
    WaitFrame();
    uint32_t blank = *CONS32_VIDEO_FRAME;
    for (uint32_t count = 0; count <= 64u; count++) {
        cmds[0].sx = (int16_t)count;
        CHECK(submitted(0, &frame) == 0);
        CHECK(count < 2u || frame.text_bytes == 64u * ROWS);
    }
    CHECK(published() == 0);
    uint32_t blanks = *CONS32_VIDEO_FRAME - blank;
    if (blanks > 66u) {
        Print("text_grows: 65 submits took %u blanks\n", blanks);
        return __LINE__;
    }
    return 0;
}

/* two_copies: a change is uploaded by two submits in a row, one to each copy, and not by the
 * third; 120 submits of changing text refuse no upload. */
static int32_t two_copies(void)
{
    Cons32G2Frame frame;
    uint32_t refusals = *UPLOAD_REFUSALS;

    glyphs[0][3] ^= 1u;
    CHECK(submitted(0, &frame) == 0 && frame.text_bytes == 64u * ROWS);
    CHECK(submitted(0, &frame) == 0 && frame.text_bytes == 64u * ROWS);
    CHECK(submitted(0, &frame) == 0 && frame.text_bytes == 0);
    for (uint32_t i = 0; i < 120u; i++) {
        glyphs[0][i % 64u] = (uint8_t)(33u + i % 90u);
        CHECK(submitted(0, &frame) == 0);
    }
    CHECK(published() == 0 && *UPLOAD_REFUSALS == refusals);
    return 0;
}

/* The part's transfer slots and list words, for a working-set comparison. */
static void snapshot(uint32_t *words, uint32_t transfers)
{
    uint32_t at = 0;

    for (uint32_t n = 0; n < transfers; n++) {
        for (uint32_t i = 0; i < 16u; i++) {
            words[at++] = SLOT(192u + n)[i];
        }
    }
    for (uint32_t i = 1; i <= transfers + 1u; i++) {
        words[at++] = LIST[i];
    }
}

/* untouched_glyphs_seen: a glyph byte changed with no other edit is uploaded by the next submit;
 * opaque text switched from replace to XOR takes two transfers, and the working set equals a
 * REBUILD's. */
static int32_t untouched_glyphs(void)
{
    Cons32G2Frame frame;

    CHECK(submitted(0, &frame) == 0); /* the copy two_copies' last change left stale */
    CHECK(submitted(0, &frame) == 0 && frame.text_bytes == 0 && frame.transfers == 1u);
    glyphs[0][10] ^= 0x20u;
    CHECK(submitted(0, &frame) == 0 && frame.text_bytes == 64u * ROWS);
    cmds[0].mode = 1u;
    CHECK(submitted(0, &frame) == 0 && frame.transfers == 2u);
    snapshot(snap[0], 2u);
    CHECK(submitted(CONS32_G2_REBUILD, &frame) == 0 && frame.transfers == 2u);
    snapshot(snap[1], 2u);
    CHECK(memcmp(snap[0], snap[1], (2u * 16u + 3u) * 4u) == 0);
    return 0;
}

/* text_irq_off: with interrupts off a submit that uploads is OK while the window is free, and
 * BUSY with nothing committed while another upload is open. */
static int32_t text_irq_off(void)
{
    uint32_t asset, fence = 0;
    Cons32G2Asset info;

    CHECK(published() == 0);
    glyphs[0][0] ^= 0x40u;
    __builtin_di();
    Cons32DeviceStatus free_window = g2_submit(&list, CONS32_G2_FLIP, &fence);
    __builtin_ei();
    OK(free_window);
    CHECK(published() == 0);
    OK(g2_asset_alloc(64u, 0, &asset));
    OK(g2_asset_info(asset, &info));
    glyphs[0][0] ^= 0x40u;
    uint32_t sequence = *COMMIT_SEQ;
    fence = 0;
    __builtin_di();
    *UPLOAD_DEST = info.vram;
    *UPLOAD_LENGTH = 64u;
    *UPLOAD_CONTROL = UPLOAD_OPEN;
    Cons32DeviceStatus open_window = g2_submit(&list, CONS32_G2_FLIP, &fence);
    *UPLOAD_CONTROL = UPLOAD_ABORT;
    __builtin_ei();
    CHECK(open_window == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence && fence == 0);
    OK(g2_submit(&list, CONS32_G2_FLIP, &fence));
    return 0;
}

int32_t main(void)
{
    static int32_t (*const tests[])(void) = {atlas_limits, many_texts, text_grows, two_copies,
                                             untouched_glyphs, text_irq_off};
    int32_t result = 0;
    uint32_t test = 0;

    for (uint32_t i = 0; i < TEXTS; i++) {
        for (uint32_t j = 0; j < 128u; j++) {
            glyphs[i][j] = (uint8_t)(33u + (i * 13u + j) % 94u);
        }
    }
    if (g2_open(CONS32_G2_1024, 0) != CONS32_DEVICE_OK ||
        g2_list_init(&list) != CONS32_DEVICE_OK) {
        result = -1;
    }
    for (; result == 0 && test < sizeof(tests) / sizeof(tests[0]); test++) {
        result = tests[test]();
    }
    if (result != 0) {
        Print("LIBG2 text test %u check %d\n", test - 1u, result);
    } else {
        Print("LIBG2 text checks passed\n");
    }
    for (;;) {
        WaitFrame();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
