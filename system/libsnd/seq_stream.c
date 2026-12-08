/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "effect_queue.h"
#include "seq_backend.h"

#include <cons32.h>

#if SND_SEQ_RESIDENT_TRIAL

enum {
    STREAM = 0x40000000u,
    STREAM_BOUND = 5,
    STREAM_PRIMING = 6,
    STREAM_DONE = 9,
    RING_MIN = 64,
    RING_MAX = 65536
};

static int32_t scale_byte_gain(int32_t point, int32_t gain)
{
    int32_t scaled = point * gain;

    return scaled >= 0 ? scaled / 256 : -((-scaled + 255) / 256);
}

static uint32_t dry_pair(int32_t point, const SndSamplePlay *play)
{
    int32_t sample = scale_byte_gain(point, (int32_t)play->volume);
    int32_t left = scale_byte_gain(sample, (int32_t)(255 - play->pan));
    int32_t right = scale_byte_gain(sample, (int32_t)play->pan);

    return ((uint32_t)left & 0xffffu) | ((uint32_t)right << 16);
}

static void prepare_dry_pcm(uint32_t *out, const SndSamplePlay *play, uint32_t address,
                            uint32_t width)
{
    uint32_t saved = *CONS32_SOUND_SRAM_ADDR;
    uint32_t remaining = play->length;
    uint32_t shift = (address & 3u) * 8u;
    uint32_t bits = width * 8u;
    uint32_t sign = 1u << (bits - 1u);
    uint32_t mask = (1u << bits) - 1u;
    int32_t gain = width == SND_SAMPLE_S8 ? 256 : 1;

    *CONS32_SOUND_SRAM_ADDR = address & ~3u;
    while (remaining != 0) {
        uint32_t word = *CONS32_SOUND_SRAM_DATA;

        for (; shift < 32u && remaining != 0; shift += bits) {
            uint32_t encoded = (word >> shift) & mask;
            int32_t point = (int32_t)(encoded ^ sign) - (int32_t)sign;

            *out++ = dry_pair(point * gain, play);
            remaining--;
        }
        shift = 0;
    }
    *CONS32_SOUND_SRAM_ADDR = saved;
}

void snd_pcm_prepare(SndEffect *effect, const SndChannelSetup *setup)
{
    const SndSamplePlay *play = &effect->sample;
    uint32_t capacity = RING_MIN;
    uint32_t *ring;
    SndEdge deadline = effect->origin;
    SndEdge now;

    if (snd_session.pcm_job != 0 || play->flags != 0 ||
        play->loop_length != 0 || play->rate != 65536u || play->length > RING_MAX ||
        !snd_seq_available()) {
        return;
    }
    snd_edge_add_word(&deadline, effect->offset);
    snd_clock_sample(&now);
    if (snd_edge_compare(&deadline, &now) <= 0) {
        return;
    }
    while (capacity < play->length) {
        capacity *= 2;
    }
    uint32_t list[2] = {STREAM, 0};
    uint32_t descriptor[4] = {0, capacity, play->length, 0};
    SeqConfig config = {list, 1, descriptor, 1, capacity * 4u, SEQ_AUTH_SOUND, 0, 0};
    uint32_t job = snd_seq_open(&config);

    if (job == 0 || !snd_seq_data(job, &ring, capacity * 4u)) {
        snd_seq_close(job);
        return;
    }
    prepare_dry_pcm(ring, play, setup->address, snd_session.samples[setup->sample_slot].format);
    snd_session.pcm_job = job;
    effect->seq_job = job;
}

void snd_pcm_stop(void)
{
    snd_seq_close(snd_session.pcm_job);
    snd_session.pcm_job = 0;
    snd_session.pcm_lane = 0;
}

void snd_pcm_cancel_pending(SndEffect *effect)
{
    if (effect->seq_job != 0) {
        snd_pcm_stop();
        effect->seq_job = 0;
    }
}

bool snd_pcm_start(SndEffect *effect, uint32_t priority)
{
    SeqStatusInfo status;

    if (effect->seq_job == 0) {
        return false;
    }
    snd_reap_channels();
    int32_t index = snd_lane_choose(snd_session.channels, priority);
    if (index < 0 || snd_session.channels[index].role != SND_LANE_FREE ||
        !snd_seq_status(effect->seq_job, &status) ||
        (status.state != STREAM_BOUND && status.state != STREAM_PRIMING) ||
        !snd_seq_publish(effect->seq_job, effect->sample.length)) {
        snd_pcm_cancel_pending(effect);
        return false;
    }
    snd_backend_channel_stop((uint32_t)index);
    snd_clear_pins((uint32_t)index);
    snd_pin_sample((uint32_t)index, effect->sample.sample & 63u);
    snd_lane_claim(snd_session.channels, (uint32_t)index, SND_LANE_EFFECT, priority);
    snd_session.pcm_lane = (uint32_t)index + 1;
    effect->lane = snd_handle(SND_HANDLE_CHANNEL, (uint32_t)index,
                              snd_session.channels[index].generation);
    effect->seq_job = 0;
    return true;
}

bool snd_pcm_playing(void)
{
    SeqStatusInfo status;

    if (snd_seq_status(snd_session.pcm_job, &status) && status.state < STREAM_DONE) {
        return true;
    }
    snd_pcm_stop();
    return false;
}

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
