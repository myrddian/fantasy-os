/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#include "../../kernel/seq_abi.h"

#define RESULT ((volatile uint32_t *)0x1100u)
#define TILES ((volatile uint32_t *)0xf0200000u)
#define GUARD 0x51aa297eu
#define LEAD 2000000u
#define WORK_STEPS 4096u

enum { READY = 1, RUNNING, DONE, FAILED };
enum {
    STATE, LINE, SETUP, COPY_BEFORE_WORK, WORK_EDGES, JOINT, PROGRESS_BEFORE,
    PROGRESS_AFTER, WORK_DIGEST, ASSET_DIGEST, COPY_AFTER_WORK, MEASURE_START, RESULT_WORDS
};

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*DataFn)(uint32_t, uint32_t *, uint32_t *);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);
typedef int32_t (*CloseFn)(uint32_t);

typedef struct Upload {
    uint32_t handle;
    StatusFn status;
    WaitFn wait;
    CloseFn close;
} Upload;

#define CHECK(test) do { if (!(test)) { RESULT[LINE] = __LINE__; return false; } } while (0)

static uint32_t source_word(uint32_t index)
{
    return (0x819e37b5u + index * 0x634a5u) ^ (index << 21);
}

static uint32_t busy_work(const volatile uint32_t *source, bool memory)
{
    uint32_t digest = 0x321675aau;
    if (memory) {
        for (uint32_t i = 0; i < WORK_STEPS; i++) {
            digest = (digest << 3) ^ (digest >> 3) ^ source[i & 127u];
        }
    } else {
        for (uint32_t i = 0; i < WORK_STEPS; i++) {
            digest = (digest << 3) ^ (digest >> 3) ^ i;
        }
    }
    return digest;
}

static bool prepare_upload(Upload *upload, uint32_t *source, uint32_t count, uint32_t target)
{
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    DataFn data = (DataFn)SymLookup("SeqData");
    upload->status = (StatusFn)SymLookup("SeqStatus");
    upload->wait = (WaitFn)SymLookup("SeqWait");
    upload->close = (CloseFn)SymLookup("SeqClose");
    CHECK(open && data && upload->status && upload->wait && upload->close);
    const uint32_t list[] = {0x20000000u, target, 0x30000000u, 0, 0, 0};
    const uint32_t descriptor[] = {0, (uint32_t)TILES, count, 0};
    SeqConfig config = {list, 3, descriptor, 1, 4u * count, SEQ_AUTH_GRAPHICS, 0, 0};
    int32_t handle = open(&config);
    CHECK(handle > 0);
    upload->handle = (uint32_t)handle;
    uint32_t base, bytes;
    CHECK(data(upload->handle, &base, &bytes) == 0 && bytes == 4u * count);
    CHECK(__builtin_movew((uint32_t *)base, source, count) == 0);
    return true;
}

static bool progress(Upload *upload, uint32_t slot)
{
    SeqStatusInfo status;
    CHECK(upload->status(upload->handle, &status) == 0 && status.error == 0);
    RESULT[slot] = status.progress;
    return true;
}

static bool verify_tiles(uint32_t count)
{
    uint32_t digest = 2166136261u;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t word = TILES[i];
        CHECK(word == source_word(i));
        digest = (digest ^ word) * 16777619u;
    }
    CHECK(TILES[count] == GUARD);
    RESULT[ASSET_DIGEST] = digest;
    return true;
}

static bool measure(Upload *upload, uint32_t *source, uint32_t count, bool memory,
                    uint32_t target)
{
    bool list = upload->handle != 0;
    for (;;) {
        uint32_t now = TimeEdges();
        if ((int32_t)(now - target) >= 0) {
            RESULT[MEASURE_START] = now - target;
            break;
        }
    }
    uint32_t begun = TimeEdges();
    if (list) {
        CHECK(progress(upload, PROGRESS_BEFORE));
    } else {
        CHECK(__builtin_movew((uint32_t *)TILES, source, count) == 0);
        RESULT[COPY_BEFORE_WORK] = TimeEdges() - begun;
        RESULT[PROGRESS_BEFORE] = count;
    }
    uint32_t work_begin = TimeEdges();
    RESULT[WORK_DIGEST] = busy_work(source, memory);
    uint32_t work_done = TimeEdges();
    RESULT[WORK_EDGES] = work_done - work_begin;
    if (list) {
        CHECK(progress(upload, PROGRESS_AFTER));
        SeqStatusInfo status;
        CHECK(upload->wait(upload->handle, SEQ_EVENT_DONE | SEQ_EVENT_ERROR, 1000, &status) == 0);
        CHECK(status.state == 9 && status.progress == count && status.error == 0);
        RESULT[COPY_AFTER_WORK] = TimeEdges() - work_done;
    } else {
        RESULT[PROGRESS_AFTER] = count;
    }
    RESULT[JOINT] = TimeEdges() - begun;
    return true;
}

static bool run(bool list, bool memory, uint32_t count)
{
    CHECK(GraphicsAcquire() == 0);
    uint32_t base = PagesTake((4u * count + 4095u) / 4096u);
    CHECK(base != 0);
    uint32_t *source = (uint32_t *)base;
    for (uint32_t i = 0; i < count; i++) {
        source[i] = source_word(i);
    }
    TILES[count] = GUARD;
    RESULT[STATE] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    RESULT[STATE] = RUNNING;
    uint32_t before = TimeEdges();
    uint32_t target = before + LEAD;
    Upload upload = {0};
    CHECK(!list || prepare_upload(&upload, source, count, target));
    RESULT[SETUP] = TimeEdges() - before;
    CHECK(RESULT[SETUP] < LEAD);
    CHECK(measure(&upload, source, count, memory, target) && verify_tiles(count));
    CHECK(!list || upload.close(upload.handle) == 0);
    PagesGive(base);
    return true;
}

static uint32_t upload_words(const char *text)
{
    if (strcmp(text, "256") == 0) {
        return 256;
    }
    if (strcmp(text, "4096") == 0) {
        return 4096;
    }
    return strcmp(text, "16384") == 0 ? 16384u : 0;
}

int main(int argc, char **argv)
{
    for (uint32_t i = 0; i < RESULT_WORDS; i++) {
        RESULT[i] = 0;
    }
    if (argc == 4) {
        uint32_t count = upload_words(argv[3]);
        if (count != 0 &&
            run(strcmp(argv[1], "list") == 0, strcmp(argv[2], "memory") == 0, count)) {
            RESULT[STATE] = DONE;
            return 0;
        }
    }
    RESULT[STATE] = FAILED;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
