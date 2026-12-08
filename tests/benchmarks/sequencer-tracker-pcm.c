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
#define PCM_PATH "/TRACKER.PCM"
#define RING_WORDS 65536u
#define CHUNK_WORDS (RING_WORDS / 2u)

enum { PHASE, ERROR_LINE, CHANNEL, RING_BYTES, STAGING_BYTES, REFILLS, READ_EDGES, COPY_EDGES, RESULT_WORDS };
enum { READY = 1, RUNNING, DONE, FAILED, PRIMED };
enum { STREAM_BOUND = 5, STREAM_DONE = 9 };
enum { FROM_RAM, STAGED_DISK, DIRECT_DISK };

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*DataFn)(uint32_t, uint32_t *, uint32_t *);
typedef int32_t (*HandleFn)(uint32_t);
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);
typedef int32_t (*PublishFn)(uint32_t, uint32_t);

typedef struct Replay {
    HandleFn close, finish;
    WaitFn wait;
    PublishFn publish;
    uint32_t handle, source, ring, frames, written, mode;
} Replay;

#define REQUIRE(check) do {                                      \
    if (!(check)) {                                              \
        if (RESULT[ERROR_LINE] == 0) {                           \
            RESULT[ERROR_LINE] = __LINE__;                       \
        }                                                        \
        return false;                                            \
    }                                                            \
} while (0)

static void kick(uint32_t phase)
{
    RESULT[PHASE] = phase;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    RESULT[PHASE] = RUNNING;
}

static bool read_pcm(const Replay *player, uint32_t buffer, uint32_t offset, uint32_t words)
{
    uint32_t start = TimeEdges();
    int32_t bytes = FileReadAt(PCM_PATH, (uint8_t *)buffer, words * 4u, offset * 4u);
    RESULT[READ_EDGES] += TimeEdges() - start;
    /* FileReadAt reports the file's total length even for a partial read. */
    REQUIRE(bytes == (int32_t)(player->frames * 4u));
    return true;
}

static bool bind(Replay *player)
{
    static const uint32_t list[] = {0x40000000u, 0};
    const uint32_t descriptor[] = {0, RING_WORDS, 0, 0};
    const SeqConfig config = {list, 1, descriptor, 1, RING_WORDS * 4u, SEQ_AUTH_SOUND, 0, 0};
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    DataFn data = (DataFn)SymLookup("SeqData");
    player->close = (HandleFn)SymLookup("SeqClose");
    player->finish = (HandleFn)SymLookup("SeqFinish");
    player->wait = (WaitFn)SymLookup("SeqWait");
    player->publish = (PublishFn)SymLookup("SeqPublish");
    REQUIRE(open && data && player->close && player->finish && player->wait &&
            player->publish && SoundAcquire() == 0);
    *CONS32_SOUND_MASTER_VOLUME = 0xffffu;
    int32_t handle = open(&config);
    REQUIRE(handle > 0);
    player->handle = (uint32_t)handle;
    uint32_t bytes;
    REQUIRE(data(player->handle, &player->ring, &bytes) == 0 && bytes == RING_WORDS * 4u);
    SeqStatusInfo status;
    REQUIRE(player->wait(player->handle, SEQ_EVENT_BOUND, 100, &status) == 0 &&
            status.state >= STREAM_BOUND && status.state < STREAM_DONE && status.stream_capacity == RING_WORDS);
    RESULT[CHANNEL] = player->handle & 3u;
    RESULT[RING_BYTES] = bytes;
    return true;
}

static bool append(Replay *player)
{
    uint32_t remaining = player->frames - player->written;
    uint32_t words = remaining < CHUNK_WORDS ? remaining : CHUNK_WORDS;
    uint32_t dest = player->ring + (player->written & (RING_WORDS - 1u)) * 4u;
    uint32_t source = player->source;

    if (player->mode == FROM_RAM) {
        source += player->written * 4u;
    } else if (player->mode == STAGED_DISK) {
        REQUIRE(read_pcm(player, source, player->written, words));
    } else if (player->mode == DIRECT_DISK) {
        REQUIRE(read_pcm(player, dest, player->written, words));
    }
    if (player->mode != DIRECT_DISK) {
        uint32_t start = TimeEdges();
        REQUIRE(__builtin_movew((uint32_t *)dest, (const uint32_t *)source, words) == 0);
        RESULT[COPY_EDGES] += TimeEdges() - start;
    }
    player->written += words;
    return true;
}

static bool refill(Replay *player)
{
    SeqStatusInfo status;
    REQUIRE(player->wait(player->handle, SEQ_EVENT_HALF_FULL, 1500, &status) == 0 &&
            status.state < STREAM_DONE && status.stream_tail - status.stream_head <= CHUNK_WORDS &&
            (status.events & SEQ_EVENT_UNDERRUN) == 0);
    REQUIRE(append(player) && player->publish(player->handle, player->written) == 0);
    RESULT[REFILLS]++;
    return true;
}

static bool prepare_source(Replay *player)
{
    int32_t bytes = FileSize(PCM_PATH);
    REQUIRE(bytes > 0 && bytes % 4 == 0);
    player->frames = (uint32_t)bytes / 4u;
    if (player->mode == DIRECT_DISK) {
        return true;
    }
    uint32_t max_words = player->mode == FROM_RAM ? player->frames : CHUNK_WORDS;
    uint32_t pages = (max_words * 4u + 4095u) / 4096u;
    player->source = PagesTake(pages);
    REQUIRE(player->source != 0);
    RESULT[STAGING_BYTES] = pages * 4096u;
    return player->mode != FROM_RAM || read_pcm(player, player->source, 0, player->frames);
}

static bool run(Replay *player)
{
    kick(READY);
    REQUIRE(prepare_source(player) && bind(player) && append(player));
    if (player->written < player->frames) {
        REQUIRE(append(player));
    }
    kick(PRIMED);
    REQUIRE(player->publish(player->handle, player->written) == 0);
    while (player->written < player->frames) {
        REQUIRE(refill(player));
    }
    SeqStatusInfo status;
    REQUIRE(player->finish(player->handle) == 0 &&
            player->wait(player->handle, SEQ_EVENT_DONE, 1500, &status) == 0 &&
            status.state == STREAM_DONE && (status.events & SEQ_EVENT_UNDERRUN) == 0);
    REQUIRE(player->close(player->handle) == 0);
    if (player->source != 0) {
        PagesGive(player->source);
    }
    RESULT[PHASE] = DONE;
    return true;
}

int main(int argc, char **argv)
{
    for (uint32_t index = 0; index < RESULT_WORDS; index++) {
        RESULT[index] = 0;
    }
    Replay player = {0};
    if (argc != 2 || (strcmp(argv[1], "ram") != 0 && strcmp(argv[1], "disk") != 0 &&
                      strcmp(argv[1], "direct") != 0)) {
        RESULT[PHASE] = FAILED;
        return 1;
    }
    if (strcmp(argv[1], "disk") == 0) {
        player.mode = STAGED_DISK;
    } else if (strcmp(argv[1], "direct") == 0) {
        player.mode = DIRECT_DISK;
    }
    if (!run(&player)) {
        RESULT[PHASE] = FAILED;
        return 1;
    }
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
