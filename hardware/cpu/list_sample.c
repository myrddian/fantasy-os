/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "list_sample.h"

#include "../devices/sound_internal.h"
#include "../devices/sound_pcm.h"
#include "list_internal.h"

#include <string.h>

static uint32_t sample_count(const uint32_t *pair)
{
    return list_argument(pair[0]);
}

static uint32_t padded_words(uint32_t count)
{
    return count + (count & 1u);
}

static uint32_t payload_address(const ListChannel *job, uint32_t word)
{
    return job->config.list_base + 8 * (job->pc + 2) + 4 * word;
}

static uint32_t authorized_lanes(const ListChannel *job)
{
    return (job->config.authority & LIST_SAMPLE_MASK) >> 16;
}

bool list_sample_header_valid(const ListChannel *job, const uint32_t *pair, uint32_t pc)
{
    uint32_t count = sample_count(pair);
    return authorized_lanes(job) != 0 && list_opcode(pair[0]) == LIST_SAMPLE_BATCH &&
           pair[1] == 0 && count <= LIST_SAMPLE_WORDS &&
           pc + 1 + padded_words(count) / 2 < job->config.list_count;
}

void list_sample_prepare(ListChannel *job)
{
    job->phase = LIST_PHASE_SAMPLE_READ;
    job->state = LIST_WAITING;
}

static void clear_batch(ListChannel *job)
{
    if (job->sample_read != 0) {
        memset(job->sample_words, 0, 4 * job->sample_read);
        job->sample_read = 0;
    }
}

bool list_sample_request(const ListChannel *job, ListRequest *request)
{
    if (request->phase != LIST_PHASE_SAMPLE_READ ||
        job->sample_read >= padded_words(sample_count(job->adjacent))) {
        return false;
    }
    request->address = payload_address(job, job->sample_read);
    return true;
}

static bool sample_word_valid(const ListChannel *job, uint32_t index, uint32_t word)
{
    return index == sample_count(job->adjacent) ? word == 0 :
           sound_channel_batch_word_valid(word, authorized_lanes(job));
}

void list_sample_complete(ListEngine *engine, uint32_t index, uint32_t word)
{
    ListChannel *job = &engine->channels[index];
    uint32_t read = job->sample_read;
    if (!sample_word_valid(job, read, word)) {
        list_terminal(engine, index, LIST_ERROR, LIST_ENDPOINT, payload_address(job, read));
        return;
    }
    job->sample_words[read] = word;
    job->sample_read++;
}

bool list_sample_waiting(const ListChannel *job)
{
    return job->phase == LIST_PHASE_SAMPLE_READ || job->phase == LIST_PHASE_SAMPLE_ARMED;
}

static void commit_one(ListEngine *engine, uint32_t index, uint8_t *devices)
{
    ListChannel *job = &engine->channels[index];
    uint32_t count = sample_count(job->adjacent);
    uint32_t invalid;
    if (!sound_channel_batch(devices, job->sample_words, count, &invalid)) {
        list_terminal(engine, index, LIST_ERROR, LIST_ENDPOINT, payload_address(job, invalid));
        return;
    }
    job->progress++;
    clear_batch(job);
    list_next(job, job->pc + 2 + padded_words(count) / 2);
}

void list_sample_commit(ListEngine *engine, uint8_t *devices, uint64_t edge)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        ListChannel *job = &engine->channels[i];
        if (!list_sample_waiting(job)) {
            continue;
        }
        bool due = job->wait_mode == 5 ? job->wait_operand == (uint32_t)edge :
                   sound_pcm_due(devices) && job->wait_operand == sound_pcm_sample(devices) + 1;
        if (due && job->phase == LIST_PHASE_SAMPLE_ARMED) {
            commit_one(engine, i, devices);
        } else if (due) {
            list_terminal(engine, i, LIST_ERROR, LIST_LATE, 0);
        }
    }
}

void list_sample_events(ListEngine *engine, const ListDeviceView *view)
{
    for (uint32_t i = 0; i < LIST_CHANNEL_COUNT; i++) {
        ListChannel *job = &engine->channels[i];
        if (job->phase != LIST_PHASE_SAMPLE_READ) {
            continue;
        }
        uint32_t current = job->wait_mode == 5 ? (uint32_t)view->clocks : view->sample;
        uint32_t distance = job->wait_operand - current;
        if (distance == 0 || distance > UINT32_MAX / 2) {
            list_terminal(engine, i, LIST_ERROR, LIST_LATE, 0);
        } else if (job->sample_read == padded_words(sample_count(job->adjacent))) {
            /* Arming after the device tick requires full preparation before the target edge. */
            job->phase = LIST_PHASE_SAMPLE_ARMED;
            job->state = LIST_ARMED;
        }
    }
}

bool list_sample_snapshot_valid(const ListChannel *job)
{
    uint32_t words = 0;
    if (list_sample_waiting(job)) {
        if (job->pc + 1 >= job->config.list_count || job->wait_mode < 5 ||
            !list_sample_header_valid(job, job->adjacent, job->pc + 1)) {
            return false;
        }
        words = padded_words(sample_count(job->adjacent));
        if ((job->phase == LIST_PHASE_SAMPLE_ARMED) != (job->sample_read == words)) {
            return false;
        }
    }
    if (job->sample_read > words) {
        return false;
    }
    for (uint32_t i = 0; i < LIST_SAMPLE_WORDS; i++) {
        uint32_t word = job->sample_words[i];
        if (i < job->sample_read ? !sample_word_valid(job, i, word) : word != 0) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
