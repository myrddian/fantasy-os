/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "probe.h"

#include <string.h>

/* LIBG2's frames, fences and waits (spec/abi/libg2-v1.md#frames-fences-and-waits), driven
 * through the owner part calls that build/libg2-core.o exports. With no argument the program
 * runs the tests that keep the session, then release_conflict, which ends it; "guard" runs
 * guard_refuses; "lessee" is the child that holds the scene lease for lease_refused. */

#define PROGRAM "/BIN/TST/G2FRAME"
#define OP_FILL 0x35u
#define RASTER 1u
#define FOREVER 0xffffffffu
#define SENTINEL 0x5EA15EA1u
#define COMMIT_PENDING 2u
#define COMMIT_STATE() ((*GFX_STATUS >> 4) & 3u)
#define OWNER_TRANSFER(n) (192u + (n))

static ProbeTransfer fill(uint32_t width, uint32_t height)
{
    ProbeTransfer t = {OP_FILL, 0, RASTER, 0, 0, width | height << 16, 7u, 0, 0};
    return t;
}

/* One part of `count` fills of the same size, committed with the raster flip. */
static Cons32DeviceStatus part(uint32_t count, uint32_t width, uint32_t height, uint32_t *fence)
{
    ProbeTransfer t = fill(width, height);

    g2_part_open();
    for (uint32_t i = 0; i < count; i++) {
        g2_part_add(&t);
    }
    return g2_part_commit(1u, fence);
}

/* A frame of about 930,000 edges, three and a half frame intervals: a full-page fill and a
 * 128-row band. */
static Cons32DeviceStatus long_part(uint32_t *fence)
{
    ProbeTransfer t = fill(1024u, 768u);

    g2_part_open();
    g2_part_add(&t);
    t.size = 1024u | 128u << 16;
    g2_part_add(&t);
    return g2_part_commit(1u, fence);
}

/* pending_span_closed: the PENDING span is finished when a commit returns. */
static bool span_closed(void)
{
    uint32_t control = *GFX_CONTROL & 3u;

    if (g2_probe_settling() || control < 2u) {
        return false;
    }
    return control == 2u || COMMIT_STATE() != COMMIT_PENDING;
}

/* one_frame: a frame runs once, between its start and its publication. */
static int32_t one_frame(void)
{
    uint32_t fence = 0;

    WaitFrame();
    OK(g2_slot_wait(true));
    uint32_t published = *FRAME_PUBLISHED;
    OK(part(1u, 64u, 64u, &fence));
    CHECK(fence == *COMMIT_SEQ && (*GFX_CONTROL & 3u) == 2u && span_closed());
    CHECK(g2_frame_wait(fence, CONS32_G2_STARTED, 0) == CONS32_DEVICE_PENDING);
    WaitFrame();
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, 0));
    CHECK((*GFX_CONTROL & 3u) == 3u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    CHECK(*FRAME_PUBLISHED == published + 1u);
    uint32_t started = *FRAME_STARTED;
    for (uint32_t blank = 0; blank < 60u; blank++) {
        WaitFrame();
    }
    CHECK(*FRAME_STARTED == started && *FRAME_PUBLISHED == published + 1u);
    return 0;
}

/* pipeline_60hz and pending_span_closed: 30 parts back to back, each waiting only for its
 * predecessor's start, start on 30 blanks in a row and no commit replaces another. */
static int32_t pipeline_60hz(void)
{
    Cons32G2Frame frame;
    uint32_t fence = 0;

    WaitFrame();
    uint32_t blank = *CONS32_VIDEO_FRAME;
    uint32_t started = *FRAME_STARTED;
    uint32_t sequence = *COMMIT_SEQ;
    for (uint32_t i = 0; i < 30u; i++) {
        OK(g2_slot_wait(true));
        OK(part(1u, 100u, 100u, &fence));
        CHECK(span_closed());
    }
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    uint32_t blanks = *CONS32_VIDEO_FRAME - blank;
    CHECK(*FRAME_STARTED == started + 30u && *COMMIT_SEQ == sequence + 30u);
    CHECK(*FRAME_COMMIT == fence && fence == sequence + 30u);
    if (blanks > 31u) {
        Print("pipeline_60hz: 30 starts took %u blanks\n", blanks);
        return __LINE__;
    }
    OK(g2_frame_status(&frame));
    CHECK(frame.cost < 100000u && frame.transfers == 1u && frame.passes == 1u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* status_words: the frame in flight as g2_frame_status reports it. */
static int32_t status_words(void)
{
    Cons32G2Frame before, after;
    uint32_t fence = 0;

    g2_shadow_invalidate(); /* every word of the part is written, as bank_words counts below */
    OK(long_part(&fence));
    OK(g2_frame_wait(fence, CONS32_G2_STARTED, FOREVER));
    OK(g2_frame_status(&before));
    WaitFrame();
    OK(g2_frame_status(&after));
    CHECK(before.state == 1u && after.state == 1u && after.remaining < before.remaining);
    CHECK(before.cost == *FRAME_COST && before.cost > 800000u && after.cost == before.cost);
    CHECK(before.issued == fence && before.started == fence && before.deferred == 0);
    CHECK(after.passes == 1u && after.transfers == 2u && after.submit_cost >= before.cost);
    CHECK(after.bank_words == 2u * 16u + 3u && after.text_bytes == 0 && after.refusal == 0);
    CHECK(g2_frame_status(NULL) == CONS32_DEVICE_INVALID);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    OK(g2_frame_status(&after));
    CHECK(after.state == 0 && after.published == fence);
    return 0;
}

/* wait_results: a fence the session did not issue and a timeout. */
static int32_t wait_results(void)
{
    uint32_t fence = 0;

    OK(long_part(&fence));
    CHECK(g2_frame_wait(fence + 1u, CONS32_G2_STARTED, 0) == CONS32_DEVICE_INVALID);
    CHECK(g2_frame_wait(fence, 3u, 0) == CONS32_DEVICE_INVALID);
    CHECK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, 1u) == CONS32_DEVICE_PENDING);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* slot_wait_busy: with interrupts off the waits return BUSY and commit nothing. */
static int32_t slot_wait_busy(void)
{
    uint32_t running = 0, pending = 0;

    OK(long_part(&running));
    OK(g2_slot_wait(true));
    OK(part(1u, 8u, 8u, &pending));
    uint32_t sequence = *COMMIT_SEQ;
    __builtin_di();
    Cons32DeviceStatus quiet = g2_slot_wait(false);
    Cons32DeviceStatus off = g2_slot_wait(true);
    Cons32DeviceStatus wait = g2_frame_wait(pending, CONS32_G2_STARTED, FOREVER);
    __builtin_ei();
    CHECK(quiet == CONS32_DEVICE_BUSY && off == CONS32_DEVICE_BUSY);
    CHECK(wait == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence && pending == sequence);
    OK(g2_frame_wait(pending, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* lease_refused: no part is written or committed while the scene is leased; with no lease one
 * part holds 223 transfers, the last in slot 191. */
static int32_t lease_refused(void)
{
    ProbeTransfer t = fill(1u, 1u);
    uint32_t fence = 0;
    int32_t child = TaskRunWith(PROGRAM, "lessee", TASK_INTERACTIVE, 0);

    CHECK(child > 0 && SceneLease(child) == 0);
    SLOT(OWNER_TRANSFER(0))[6] = SENTINEL;
    LIST[1] = SENTINEL;
    LIST[2] = SENTINEL;
    uint32_t sequence = *COMMIT_SEQ;
    CHECK(part(1u, 4u, 4u, &fence) == CONS32_DEVICE_BUSY && *COMMIT_SEQ == sequence);
    CHECK(SLOT(OWNER_TRANSFER(0))[6] == SENTINEL && LIST[1] == SENTINEL && LIST[2] == SENTINEL);
    CHECK(TaskWait(child) == 0 && SceneLessee() == 0);
    g2_shadow_invalidate(); /* the probe wrote the bank behind the library */

    g2_part_open();
    CHECK(g2_part_fits(223u, 13u, 0) && !g2_part_fits(224u, 0, 0) && !g2_part_fits(0, 14u, 0));
    for (uint32_t i = 0; i < 223u; i++) {
        g2_part_add(&t);
    }
    CHECK(!g2_part_fits(1u, 0, 0) && g2_part_fits(0, 13u, 0));
    OK(g2_part_commit(1u, &fence));
    CHECK(LIST[223] == (OP_FILL << 24 | 191u) && LIST[224] == JUMP_512);
    CHECK(LIST[63] == (OP_FILL << 24 | 254u) && LIST[64] == (OP_FILL << 24 | 32u));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* refused_reused: a part refused while the commit before it is still pending reuses that
 * commit's stamp and discards its set (mmio-v14.md, COMMIT step 2). Neither stamp then starts,
 * so the last issued is the running frame's again, the next slot wait is not CONFLICT and the
 * next part is published. */
static int32_t refused_reused(void)
{
    ProbeTransfer bad = fill(8u, 8u);
    uint32_t running = 0, pending = 0, refused = 0, fence = 0;
    Cons32G2Frame frame;

    bad.color = 256u; /* COLOR above 255: the device refuses the set */
    OK(long_part(&running));
    OK(g2_slot_wait(true));
    OK(part(1u, 8u, 8u, &pending));
    g2_part_open();
    g2_part_add(&bad);
    CHECK(g2_part_commit(1u, &refused) == CONS32_DEVICE_REFUSED && refused == pending);
    OK(g2_frame_status(&frame));
    CHECK(frame.issued == running);
    OK(g2_slot_wait(true));
    OK(part(1u, 8u, 8u, &fence));
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    return 0;
}

/* wait_results, the release: a GRAPHICS_RELEASE written before a commit starts discards it, and
 * the wait for it returns CONFLICT. The session has then lost the screen and is closed. */
static int32_t release_conflict(void)
{
    uint32_t running = 0, discarded = 0;

    OK(long_part(&running));
    OK(g2_slot_wait(true));
    OK(part(1u, 8u, 8u, &discarded));
    *GRAPHICS_RELEASE = 1;
    CHECK(g2_frame_wait(discarded, CONS32_G2_STARTED, FOREVER) == CONS32_DEVICE_CONFLICT);
    CHECK(g2_slot_wait(true) == CONS32_DEVICE_CONFLICT);
    for (uint32_t blank = 0; blank < 8u; blank++) {
        WaitFrame();
    }
    CHECK(*FRAME_COMMIT == running && *COMMIT_SEQ == discarded);
    OK(g2_close());
    return 0;
}

static int32_t frames(void)
{
    OK(g2_open(CONS32_G2_1024, 0));
    CHECK(one_frame() == 0);
    CHECK(pipeline_60hz() == 0);
    CHECK(status_words() == 0);
    CHECK(wait_results() == 0);
    CHECK(slot_wait_busy() == 0);
    CHECK(lease_refused() == 0);
    CHECK(refused_reused() == 0);
    return release_conflict();
}

/* guard_refuses, one trial: with every span from `from` on failing, a part of two fills writes
 * nothing after the failed span. Spans 1 and 2 write the slots, 3 the list words with JUMP 512,
 * 4 is the commit's start and 5 its PENDING span. */
static int32_t refused_from(uint32_t from)
{
    uint32_t fence = 0;

    SLOT(OWNER_TRANSFER(0))[6] = SENTINEL;
    SLOT(OWNER_TRANSFER(1))[6] = SENTINEL;
    LIST[1] = SENTINEL;
    g2_shadow_invalidate(); /* the probe wrote the bank behind the library */
    uint32_t sequence = *COMMIT_SEQ;
    uint32_t control = *GFX_CONTROL;
    g2_probe_fail_from(from);
    Cons32DeviceStatus status = part(2u, 16u, 16u, &fence);
    g2_probe_fail_from(0);
    CHECK(status == CONS32_DEVICE_CONFLICT && !g2_probe_settling());
    CHECK((SLOT(OWNER_TRANSFER(0))[6] == SENTINEL) == (from <= 1u));
    CHECK((SLOT(OWNER_TRANSFER(1))[6] == SENTINEL) == (from <= 2u));
    CHECK((LIST[1] == SENTINEL) == (from <= 3u));
    if (from <= 4u) {
        CHECK(*COMMIT_SEQ == sequence && *GFX_CONTROL == control);
    } else {
        CHECK(*COMMIT_SEQ == sequence + 1u && (*GFX_CONTROL & 3u) == 3u);
    }
    return 0;
}

static int32_t guard_refuses(void)
{
    uint32_t fence = 0;

    OK(g2_open(CONS32_G2_1024, 0));
    g2_probe_fail_from(0);
    OK(part(2u, 16u, 16u, &fence));
    CHECK(g2_probe_spans() >= 5u);
    OK(g2_frame_wait(fence, CONS32_G2_PUBLISHED, FOREVER));
    for (uint32_t from = 1; from <= 5u; from++) {
        CHECK(refused_from(from) == 0);
    }
    /* The kernel's release at a handover discards the commit whose PENDING span failed. */
    *GRAPHICS_RELEASE = 1;
    OK(g2_close());
    return 0;
}

int32_t main(int argc, char **argv)
{
    const char *name = argc > 1 ? argv[1] : "";
    int32_t result;

    if (strcmp(name, "lessee") == 0) {
        for (uint32_t blank = 0; blank < 20u; blank++) {
            WaitFrame();
        }
        return 0;
    }
    result = strcmp(name, "guard") == 0 ? guard_refuses() : frames();
    if (result) {
        Print("LIBG2 frame check %d\n", result);
        return 1;
    }
    Print("LIBG2 frame checks passed\n");
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
