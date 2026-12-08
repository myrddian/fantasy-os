/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

#include "../../kernel/seq_abi.h"
#include "sequencer-wav-fixture.h"

#define SECTOR_BYTES 512u
#define WAV_RATE 44100u
#define WAV_PATH "/STREAM.WAV"
#define REFILL_LIMIT 300u

enum { READY = 1, RUNNING = 2, DONE = 3, FAILED = 4 };
enum { HALF_RING, EARLY, READ_AHEAD, CPU_LOAD };
enum { STREAM_BOUND = 5, STREAM_PLAYING = 7, STREAM_DONE = 9 };

typedef int32_t (*OpenFn)(const SeqConfig *);
typedef int32_t (*HandleFn)(uint32_t);
typedef int32_t (*DataFn)(uint32_t, uint32_t *, uint32_t *);
typedef int32_t (*StatusFn)(uint32_t, SeqStatusInfo *);
typedef int32_t (*WaitFn)(uint32_t, uint32_t, uint32_t, SeqStatusInfo *);
typedef int32_t (*PublishFn)(uint32_t, uint32_t);

typedef struct Refill {
    uint32_t offset, bytes, read_edges, service_edges, ring_before, ring_after, playing, read_bytes;
} Refill;

typedef struct Player {
    HandleFn close, finish;
    StatusFn status;
    WaitFn wait;
    PublishFn publish;
    uint32_t staging, chunk, handle, ring, ring_words, data_offset, data_bytes, file_bytes;
    uint32_t submitted, start, calls, mode, staging_bytes, cache_offset, cache_limit;
} Player;

static Refill refills[REFILL_LIMIT];

#define REQUIRE(check) do {                                      \
    if (!(check)) {                                              \
        if (RESULT[ERROR_LINE] == 0) {                           \
            RESULT[ERROR_LINE] = __LINE__;                       \
        }                                                        \
        return false;                                            \
    }                                                            \
} while (0)

static uint32_t word(const uint8_t *bytes)
{
    return bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static bool valid_fmt(const uint8_t *bytes, uint32_t size)
{
    return size == 16 && word(bytes) == 0x00020001u && word(bytes + 4) == WAV_RATE &&
           word(bytes + 8) == 4 * WAV_RATE && word(bytes + 12) == 0x00100004u;
}

static bool read_header(Player *player)
{
    uint8_t *header = (uint8_t *)player->staging;
    int32_t length = FileReadAt(WAV_PATH, header, SECTOR_BYTES, 0);
    REQUIRE(length >= (int32_t)SECTOR_BYTES);
    player->file_bytes = (uint32_t)length;
    REQUIRE(memcmp(header, "RIFF", 4) == 0 && memcmp(header + 8, "WAVE", 4) == 0 &&
            word(header + 4) == player->file_bytes - 8);
    bool format = false;
    for (uint32_t pos = 12; pos <= SECTOR_BYTES - 8;) {
        uint32_t size = word(header + pos + 4);
        if (memcmp(header + pos, "data", 4) == 0) {
            REQUIRE(format && size != 0 && size % 4 == 0 &&
                    size == player->file_bytes - (pos + 8));
            player->data_offset = pos + 8;
            player->data_bytes = size;
            return true;
        }
        REQUIRE(size <= SECTOR_BYTES - pos - 8);
        if (memcmp(header + pos, "fmt ", 4) == 0) {
            REQUIRE(valid_fmt(header + pos + 8, size));
            format = true;
        }
        pos += 8 + ((size + 1u) & ~1u);
    }
    REQUIRE(false);
    return false;
}

static bool open_stream(Player *player)
{
    static const uint32_t list[2] = {0x40000000u, 0};
    uint32_t descriptor[4] = {0, player->ring_words, 0, 0};
    SeqConfig config = {list, 1, descriptor, 1, 4u * player->ring_words, SEQ_AUTH_SOUND, 0, 0};
    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    DataFn data = (DataFn)SymLookup("SeqData");
    player->close = (HandleFn)SymLookup("SeqClose");
    player->finish = (HandleFn)SymLookup("SeqFinish");
    player->status = (StatusFn)SymLookup("SeqStatus");
    player->wait = (WaitFn)SymLookup("SeqWait");
    player->publish = (PublishFn)SymLookup("SeqPublish");
    REQUIRE(open && data && player->close && player->finish && player->status &&
            player->wait && player->publish && SoundAcquire() == 0);
    *CONS32_SOUND_MASTER_VOLUME = 0xffffu;
    int32_t handle = open(&config);
    REQUIRE(handle > 0);
    player->handle = (uint32_t)handle;
    uint32_t bytes;
    REQUIRE(data(player->handle, &player->ring, &bytes) == 0 && bytes == 4u * player->ring_words);
    SeqStatusInfo bound;
    REQUIRE(player->wait(player->handle, SEQ_EVENT_BOUND, 100, &bound) == 0 &&
            bound.stream_capacity == player->ring_words && bound.state >= STREAM_BOUND);
    RESULT[RING_BASE] = player->ring;
    RESULT[RING_WORDS] = player->ring_words;
    RESULT[PCM_CHANNEL] = player->handle & 3u;
    return true;
}

static bool read_status(Player *player, SeqStatusInfo *status)
{
    REQUIRE(player->status(player->handle, status) == 0 && status->state < STREAM_DONE &&
            (status->events & (SEQ_EVENT_UNDERRUN | SEQ_EVENT_ERROR | SEQ_EVENT_CANCELLED)) == 0);
    return true;
}

static bool fill_staging(Player *player, Refill *log, uint32_t offset)
{
    if (offset < player->cache_limit) {
        REQUIRE(offset >= player->cache_offset && log->bytes <= player->cache_limit - offset);
        return true;
    }
    uint32_t remaining = player->data_bytes - offset;
    log->read_bytes = remaining < player->staging_bytes ? remaining : player->staging_bytes;
    RESULT[READ_ACTIVE] = 1;
    uint32_t begin = TimeEdges();
    int32_t size = FileReadAt(WAV_PATH, (uint8_t *)player->staging, log->read_bytes,
                              player->data_offset + offset);
    log->read_edges = TimeEdges() - begin;
    RESULT[READ_ACTIVE] = 0;
    REQUIRE(size == (int32_t)player->file_bytes);
    player->cache_offset = offset;
    player->cache_limit = offset + log->read_bytes;
    return true;
}

static bool stage_chunk(Player *player, uint32_t offset, uint32_t reserve, bool publish)
{
    REQUIRE(player->calls < REFILL_LIMIT && offset < player->data_bytes);
    Refill *log = &refills[player->calls];
    uint32_t remaining = player->data_bytes - offset;
    uint32_t bytes = remaining < player->chunk ? remaining : player->chunk;
    uint32_t frames = bytes / 4u;
    uint32_t frame = player->submitted & (player->ring_words - 1u);
    REQUIRE(frame + frames <= player->ring_words);
    log->offset = offset;
    log->bytes = bytes;
    log->ring_before = reserve;
    log->playing = publish;
    uint32_t begin = TimeEdges();
    REQUIRE(fill_staging(player, log, offset));
    uint32_t source = player->staging + offset - player->cache_offset;
    uint32_t left = __builtin_movew((uint32_t *)player->ring + frame, (const uint32_t *)source, frames);
    REQUIRE(left == 0);
    SeqStatusInfo status;
    REQUIRE(read_status(player, &status));
    log->ring_after = status.stream_tail - status.stream_head;
    player->submitted += frames;
    if (publish) {
        REQUIRE(player->publish(player->handle, player->submitted) == 0);
        RESULT[PUBLISHED_WORDS] = player->submitted;
    }
    log->service_edges = TimeEdges() - begin;
    player->calls++;
    RESULT[TRACE_COUNT] = player->calls;
    return true;
}

static bool fill_and_play(Player *player)
{
    REQUIRE(player->data_bytes > 4u * player->chunk);
    REQUIRE(stage_chunk(player, 0, 0, false) &&
            stage_chunk(player, player->chunk, 0, false));
    RESULT[PREFILL_WORDS] = player->submitted;
    REQUIRE(player->publish(player->handle, player->submitted) == 0);
    RESULT[PUBLISHED_WORDS] = player->submitted;
    RESULT[FIRST_PUBLISH_EDGES] = TimeEdges() - player->start;
    if (player->mode == CPU_LOAD) {
        wav_load_release();
    }
    uint32_t threshold = player->ring_words / 2u;
    if (player->mode == EARLY || player->mode == READ_AHEAD) {
        threshold = player->ring_words - player->chunk / 4u;
    }
    for (uint32_t offset = 2 * player->chunk; offset < player->data_bytes; offset += player->chunk) {
        SeqStatusInfo status;
        REQUIRE(read_status(player, &status));
        while (status.stream_tail - status.stream_head > threshold) {
            TaskSleep(10);
            REQUIRE(read_status(player, &status));
        }
        REQUIRE(stage_chunk(player, offset, status.stream_tail - status.stream_head, true));
    }
    REQUIRE(player->finish(player->handle) == 0);
    SeqStatusInfo done;
    REQUIRE(player->wait(player->handle, SEQ_EVENT_DONE, 1000, &done) == 0 &&
            done.state == STREAM_DONE && (done.events & SEQ_EVENT_UNDERRUN) == 0);
    return true;
}

static bool run(Player *player)
{
    player->staging_bytes = player->mode == READ_AHEAD ? 4u * player->chunk : player->chunk;
    player->staging = PagesTake(player->staging_bytes / 4096u);
    REQUIRE(player->staging != 0);
    player->ring_words = player->chunk;
    RESULT[CHUNK_BYTES] = player->chunk;
    RESULT[STAGING_BYTES] = player->staging_bytes;
    RESULT[TRACE_BASE] = (uint32_t)refills;
    RESULT[PHASE] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    RESULT[PHASE] = RUNNING;
    player->start = TimeEdges();
    REQUIRE(read_header(player));
    RESULT[DATA_OFFSET] = player->data_offset;
    RESULT[DATA_BYTES] = player->data_bytes;
    REQUIRE(open_stream(player));
    int32_t worker = 0;
    if (player->mode == CPU_LOAD) {
        worker = wav_load_spawn();
        REQUIRE(worker > 0);
    }
    bool played = fill_and_play(player);
    RESULT[ELAPSED_EDGES] = TimeEdges() - player->start;
    if (worker > 0) {
        REQUIRE(wav_load_join(worker) == 0);
    }
    int32_t closed = player->close(player->handle);
    REQUIRE(played && closed == 0);
    PagesGive(player->staging);
    RESULT[PHASE] = DONE;
    return true;
}

static bool choose_mode(Player *player, int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        return false;
    }
    if (strcmp(argv[1], "32768") == 0) {
        player->chunk = 32768;
    } else if (strcmp(argv[1], "8192") == 0) {
        player->chunk = 8192;
    } else if (strcmp(argv[1], "16384") == 0) {
        player->chunk = 16384;
    } else {
        return false;
    }
    if (argc == 2 || strcmp(argv[2], "default") == 0) {
        return true;
    }
    if (strcmp(argv[2], "early") == 0) {
        player->mode = EARLY;
    } else if (strcmp(argv[2], "ahead") == 0 && player->chunk == 8192) {
        player->mode = READ_AHEAD;
    } else if (strcmp(argv[2], "load") == 0) {
        player->mode = CPU_LOAD;
    } else {
        return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    for (uint32_t i = 0; i < RESULT_WORDS; i++) {
        RESULT[i] = 0;
    }
    Player player = {0};
    if (choose_mode(&player, argc, argv) && run(&player)) {
        return 0;
    }
    RESULT[PHASE] = FAILED;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
