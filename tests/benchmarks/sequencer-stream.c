/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <kernel.h>
#include <string.h>

/* Same host/guest mailbox and result aperture as the ordinary sequencer benchmark. */
#define RESULT ((volatile uint32_t *)0x1100u)
#define FILE_BYTES 32768u
#define WORDS_PER_GROUP 16u

enum { READY = 1, RUNNING = 2, DONE = 3, FAILED = 4, VERIFYING = 5 };
enum { FULL, SERIAL, PIPELINE };
enum {
    PHASE, ELAPSED, CHUNK, CONSUMER, PRODUCER, READ_IN_FLIGHT, COMPUTING,
    WORDS_DONE, HASH, READ_COUNT, FIRST_READY, MAX_READ, WAIT_EDGES, WAIT_YIELDS,
    BUFFER_0, BUFFER_1, BUFFER_BYTES, RESULT_WORDS
};

static uint32_t chunk_bytes, slot_base[2], started, hash = 2166136261u;
static volatile bool full[2];
static volatile bool producer_failed;

static uint32_t expected_word(uint32_t index)
{
    return (index * 0x49cf13u) ^ ((index >> 4) * 0x85e99bu) ^ 0x32664a32u;
}

static bool read_data(uint32_t base, uint32_t bytes, uint32_t offset)
{
    RESULT[READ_IN_FLIGHT] = offset / 512u + 1;
    uint32_t before = TimeEdges();
    int32_t size = offset == 0 && bytes == FILE_BYTES ?
                   FileRead("/STREAM.BIN", (uint8_t *)base, bytes) :
                   FileReadAt("/STREAM.BIN", (uint8_t *)base, bytes, offset);
    uint32_t end = TimeEdges();
    RESULT[READ_IN_FLIGHT] = 0;
    if (size != FILE_BYTES) {
        return false;
    }
    if (RESULT[READ_COUNT] == 0) {
        RESULT[FIRST_READY] = end - started;
    }
    RESULT[READ_COUNT]++;
    if (end - before > RESULT[MAX_READ]) {
        RESULT[MAX_READ] = end - before;
    }
    return true;
}

static bool consume(uint32_t base, uint32_t offset)
{
    RESULT[COMPUTING] = 1;
    uint32_t first = offset / 4u;
    const uint32_t *words = (const uint32_t *)base;
    for (uint32_t i = 0; i < chunk_bytes / 4u; i += WORDS_PER_GROUP) {
        for (uint32_t j = i; j < i + WORDS_PER_GROUP; j++) {
            uint32_t word = words[j];
            if (word != expected_word(first + j)) {
                RESULT[COMPUTING] = 0;
                return false;
            }
            hash = (hash ^ word) * 16777619u;
        }
        RESULT[WORDS_DONE] = first + i + WORDS_PER_GROUP;
    }
    RESULT[COMPUTING] = 0;
    return true;
}

static void produce(void)
{
    for (uint32_t off = 0, slot = 0; off < FILE_BYTES; off += chunk_bytes, slot ^= 1u) {
        while (full[slot]) {
            TaskYield();
        }
        if (!read_data(slot_base[slot], chunk_bytes, off)) {
            producer_failed = true;
            TaskExit(1);
        }
        full[slot] = true;
        TaskYield();
    }
}

static bool pipeline(void)
{
    int32_t reader = TaskSpawnFn(&produce, "stream reader", TASK_INTERACTIVE, 1);
    if (reader <= 0) {
        return false;
    }
    RESULT[PRODUCER] = (uint32_t)reader;
    for (uint32_t off = 0, slot = 0; off < FILE_BYTES; off += chunk_bytes, slot ^= 1u) {
        uint32_t before = TimeEdges();
        while (!full[slot] && !producer_failed) {
            RESULT[WAIT_YIELDS]++;
            TaskYield();
        }
        RESULT[WAIT_EDGES] += TimeEdges() - before;
        if (producer_failed) {
            return false;
        }
        /* Start the next read before consuming this slot. The producer can then block
         * inside FileReadAt, or finish synchronously and hand the CPU back. */
        if (off + chunk_bytes < FILE_BYTES && !full[slot ^ 1u]) {
            TaskYield();
        }
        if (!consume(slot_base[slot], off)) {
            return false;
        }
        full[slot] = false;
    }
    return TaskWait(reader) == 0;
}

static bool serial(uint32_t mode)
{
    if (mode == FULL && !read_data(slot_base[0], FILE_BYTES, 0)) {
        return false;
    }
    for (uint32_t off = 0; off < FILE_BYTES; off += chunk_bytes) {
        uint32_t base = slot_base[0];
        if (mode == FULL) {
            base += off;
        } else if (!read_data(base, chunk_bytes, off)) {
            return false;
        }
        if (!consume(base, off)) {
            return false;
        }
    }
    return true;
}

static bool run_stream(uint32_t mode)
{
    uint32_t bytes = mode == FULL ? FILE_BYTES : chunk_bytes;
    uint32_t pages = (bytes + 4095u) / 4096u;
    slot_base[0] = PagesTake(pages);
    if (mode == PIPELINE) {
        slot_base[1] = PagesTake(pages);
    }
    if (slot_base[0] == 0 || (mode == PIPELINE && slot_base[1] == 0)) {
        return false;
    }
    for (uint32_t i = 0; i < RESULT_WORDS; i++) {
        RESULT[i] = 0;
    }
    RESULT[CHUNK] = chunk_bytes;
    RESULT[CONSUMER] = (uint32_t)TaskId();
    RESULT[BUFFER_0] = slot_base[0];
    RESULT[BUFFER_1] = slot_base[1];
    RESULT[BUFFER_BYTES] = pages * 4096u * (mode == PIPELINE ? 2u : 1u);
    RESULT[PHASE] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    (void)*CONS32_MAILBOX_RECEIVE;
    RESULT[PHASE] = RUNNING;
    started = TimeEdges();
    bool valid = mode == PIPELINE ? pipeline() : serial(mode);
    RESULT[ELAPSED] = TimeEdges() - started;
    if (!valid) {
        return false;
    }
    RESULT[HASH] = hash;
    RESULT[PHASE] = VERIFYING;
    PagesGive(slot_base[0]);
    if (mode == PIPELINE) {
        PagesGive(slot_base[1]);
    }
    RESULT[PHASE] = DONE;
    return true;
}

int main(int argc, char **argv)
{
    uint32_t mode = FULL;
    if (argc == 3) {
        if (strcmp(argv[1], "serial") == 0) {
            mode = SERIAL;
        } else if (strcmp(argv[1], "pipeline") == 0) {
            mode = PIPELINE;
        }
        if (strcmp(argv[2], "1024") == 0) {
            chunk_bytes = 1024;
        } else if (strcmp(argv[2], "4096") == 0) {
            chunk_bytes = 4096;
        } else if (strcmp(argv[2], "8192") == 0) {
            chunk_bytes = 8192;
        }
        if (chunk_bytes != 0 && run_stream(mode)) {
            return 0;
        }
    }
    RESULT[PHASE] = FAILED;
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
