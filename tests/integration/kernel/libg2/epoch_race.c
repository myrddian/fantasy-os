/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "epoch.h"

#include <string.h>

/* handover_race (design ruling V16): a borrow may land before any guarded span of the lender's
 * work, a 256 KiB asset upload and a long frame's commit, the PENDING span between COMMIT and its
 * settle among them. The probe switch hands the screen over just before span n: the lender starts
 * the racer, which borrows; the lender's spans from n on must write nothing. The racer takes a
 * snapshot of the device after its g2_open has published, waits 10 blanks while the lender's
 * work goes on, and exits 0 only if GFX_CONTROL, COMMIT_SEQ, the refusal counters, the upload
 * state and a checksum of both working banks are unchanged. The lender then gets the screen back
 * and restores. A dry run counts the spans and finds the PENDING span. */

#define UPLOAD_BYTES 262144u
#define WATCH_BLANKS 10u
#define SETTLE_MS 50u /* from the lent event until the racer's open has published */
#define AFTER_BLANKS 20u /* the lender works on this long after the handover */
#define REPRESENTATIVE 5u
#define UPLOAD_STATUS GFX_REGISTER(0x34Cu)
#define UPLOAD_REMAINING GFX_REGISTER(0x350u)
#define COMMIT_REFUSALS GFX_REGISTER(0x330u)
#define UPLOAD_REFUSALS GFX_REGISTER(0x334u)
#define BANK_WORDS (256u * 16u + 1024u)
#define SNAPSHOT_WORDS 7u

static uint8_t image[UPLOAD_BYTES];
static uint32_t asset;
static uint32_t pending_span;
static uint32_t span_seen;
static volatile int32_t racer;

/* The lender's work: the upload and the commit of a long frame, waited to its publication. Each
 * call may return CONFLICT or LOST once the screen has gone: nothing is written then. */
static void work(void)
{
    uint32_t done = 0, fence = 0;

    (void)g2_asset_upload(asset, 0, image, UPLOAD_BYTES, &done);
    if (epoch_long_part(&fence) == CONS32_DEVICE_OK) {
        (void)g2_frame_wait(fence, CONS32_G2_PUBLISHED, EPOCH_FOREVER);
    }
}

static void find_pending(void)
{
    span_seen++;
    if (pending_span == 0 && g2_probe_settling()) {
        pending_span = span_seen;
    }
    g2_probe_before_span(1u, &find_pending);
}

/* The handover at the chosen span: the racer borrows, and the lender waits for its open. */
static void hand_over(void)
{
    racer = TaskRunWith(EPOCH_PROGRAM, "racer", TASK_INTERACTIVE, 0);
    if (racer > 0 && epoch_graphics_event() == EPOCH_LENT) {
        TaskSleep(SETTLE_MS);
    }
}

/* One handover before span n: the work runs on while the racer watches, then the lender waits
 * for its verdict and restores. 0, or the line of the failed check. */
static int32_t race_at(uint32_t span)
{
    racer = 0;
    g2_probe_before_span(span, &hand_over);
    for (uint32_t i = 0; i < 64u && racer == 0; i++) {
        work();
    }
    g2_probe_before_span(0, NULL);
    CHECK(racer > 0);
    uint32_t start = *CONS32_VIDEO_FRAME;
    while (*CONS32_VIDEO_FRAME - start < AFTER_BLANKS) {
        work(); /* every call is CONFLICT now, and writes nothing */
        TaskSleep(1);
    }
    CHECK(TaskWait(racer) == 0);
    CHECK(epoch_graphics_event() == EPOCH_RETURNED);
    OK(g2_restore());
    return 0;
}

static int32_t count_spans(uint32_t *spans)
{
    g2_probe_fail_from(0);
    pending_span = 0;
    span_seen = 0;
    g2_probe_before_span(1u, &find_pending);
    work();
    g2_probe_before_span(0, NULL);
    *spans = g2_probe_spans();
    g2_probe_fail_from(0);
    CHECK(*spans > 2u && pending_span != 0);
    return 0;
}

int32_t epoch_race(uint32_t first, uint32_t last)
{
    bool all = first != 0;
    uint32_t spans = 0;

    memset(image, 0x5A, sizeof(image));
    OK(g2_open(CONS32_G2_1024, 0));
    OK(g2_asset_alloc(UPLOAD_BYTES, CONS32_G2_ASSET_PAGE, &asset));
    int32_t result = count_spans(&spans);
    if (result != 0) {
        return result;
    }
    CHECK(GraphicsLend(1) == 0);
    uint32_t chosen[REPRESENTATIVE] = {1u, 2u, spans / 2u, pending_span, spans};
    if (all && (last == 0 || last > spans)) {
        last = spans;
    }
    uint32_t count = all ? (last >= first ? last - first + 1u : 0) : REPRESENTATIVE;
    for (uint32_t i = 0; i < count && result == 0; i++) {
        uint32_t span = all ? first + i : chosen[i];
        result = race_at(span);
        if (result != 0) {
            Print("LIBG2 epoch race at span %u of %u\n", span, spans);
        }
    }
    if (result == 0) {
        Print("LIBG2 epoch race %u spans of %u, pending span %u\n", count, spans, pending_span);
    }
    return result;
}

static uint32_t banks_sum(void)
{
    uint32_t sum = 0;

    for (uint32_t i = 0; i < BANK_WORDS; i++) {
        sum = (sum << 1 | sum >> 31) ^ SLOT(0)[i];
    }
    return sum;
}

static void snapshot(uint32_t *words)
{
    words[0] = *GFX_CONTROL;
    words[1] = *COMMIT_SEQ;
    words[2] = *COMMIT_REFUSALS;
    words[3] = *UPLOAD_REFUSALS;
    words[4] = *UPLOAD_STATUS;
    words[5] = *UPLOAD_REMAINING;
    words[6] = banks_sum();
}

/* The racer: its open borrows the screen and publishes; then nothing the lender does may change
 * the device. Exit 0 when unchanged, 1 when changed, 2 when the open failed. */
int32_t epoch_racer(void)
{
    uint32_t before[SNAPSHOT_WORDS], after[SNAPSHOT_WORDS];

    if (g2_open(CONS32_G2_640, 0) != CONS32_DEVICE_OK) {
        return 2;
    }
    snapshot(before);
    for (uint32_t i = 0; i < WATCH_BLANKS; i++) {
        WaitFrame();
    }
    snapshot(after);
    return memcmp(before, after, sizeof(before)) == 0 ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
