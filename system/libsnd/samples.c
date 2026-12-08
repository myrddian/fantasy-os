/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <stddef.h>

static uint32_t sample_extent(uint32_t bytes)
{
    return (bytes + 3u) & ~3u;
}

/* Live and staged extents are disjoint, so gaps coalesce when a slot is retired. */
static bool first_fit(uint32_t bytes, uint32_t *out)
{
    uint32_t start = 0;

    while (bytes <= SND_SAMPLE_BYTES - start) {
        const SndSample *next = NULL;
        uint32_t end = SND_SAMPLE_BYTES;

        for (uint32_t index = 0; index < SND_SAMPLE_SLOTS; index++) {
            const SndSample *sample = &snd_session.samples[index];

            if (sample->state != SND_SLOT_FREE &&
                sample->address >= start && sample->address < end) {
                next = sample;
                end = sample->address;
            }
        }
        if (bytes <= end - start) {
            *out = start;
            return true;
        }
        start = next->address + sample_extent(next->bytes);
    }
    return false;
}

static SndSample *find_sample(uint32_t handle)
{
    int32_t index = snd_handle_index(SND_HANDLE_SAMPLE, handle, SND_SAMPLE_SLOTS);

    if (index >= 0 && snd_session.samples[index].state != SND_SLOT_FREE &&
        snd_session.samples[index].generation == handle >> 8) {
        return &snd_session.samples[index];
    }
    return NULL;
}

Cons32DeviceStatus snd_sample_begin(uint32_t byte_count, uint32_t format, uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    uint32_t address;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_session.music_count != 0) {
        return CONS32_DEVICE_BUSY;
    }
    if (byte_count == 0 || byte_count > SND_SAMPLE_BYTES ||
        (format != SND_SAMPLE_S8 && format != SND_SAMPLE_S16) ||
        (format == SND_SAMPLE_S16 && (byte_count & 1u) != 0) ||
        !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }

    for (uint32_t index = 0; index < SND_SAMPLE_SLOTS; index++) {
        SndSample *sample = &snd_session.samples[index];

        if (sample->state == SND_SLOT_FREE && sample->generation < SND_GEN_MAX) {
            if (!first_fit(sample_extent(byte_count), &address)) {
                break;
            }
            sample->generation++;
            sample->address = address;
            sample->bytes = byte_count;
            sample->written = 0;
            sample->format = format;
            sample->state = SND_SLOT_STAGED;
            *out = snd_handle(SND_HANDLE_SAMPLE, index, sample->generation);
            return CONS32_DEVICE_OK;
        }
    }
    return CONS32_DEVICE_NO_SPACE;
}

Cons32DeviceStatus snd_sample_write(uint32_t handle, uint32_t offset, const uint8_t *data,
                                   uint32_t byte_count)
{
    Cons32DeviceStatus status = snd_owner();
    SndSample *sample;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (snd_session.music_count != 0) {
        return CONS32_DEVICE_BUSY;
    }
    sample = find_sample(handle);
    if (sample == NULL || sample->state != SND_SLOT_STAGED || offset != sample->written ||
        byte_count == 0 || byte_count > SND_UPLOAD_LIMIT ||
        byte_count > sample->bytes - offset ||
        ((byte_count & 3u) != 0 && byte_count != sample->bytes - offset) ||
        !snd_buffer(data, byte_count, 1)) {
        return CONS32_DEVICE_INVALID;
    }

#if __CONS32_PROFILE__
    status = snd_backend_upload(sample->address + offset, data, byte_count);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
#else
    snd_backend_upload(sample->address + offset, data, byte_count);
#endif
    sample->written += byte_count;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_commit(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    SndSample *sample;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    sample = find_sample(handle);
    if (sample == NULL || sample->state != SND_SLOT_STAGED || sample->written != sample->bytes) {
        return CONS32_DEVICE_INVALID;
    }
    sample->state = SND_SLOT_READY;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_free(uint32_t handle)
{
    Cons32DeviceStatus status = snd_owner();
    SndSample *sample;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    sample = find_sample(handle);
    if (sample == NULL) {
        return CONS32_DEVICE_INVALID;
    }
    snd_reap_channels();
    if (snd_sample_pinned(handle & 63u) || snd_session.pending_sample_refs[handle & 63u] != 0) {
        return CONS32_DEVICE_BUSY;
    }
    sample->state = SND_SLOT_FREE;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_sample_upload(const uint8_t *data, uint32_t byte_count, uint32_t format,
                                    uint32_t *out)
{
    Cons32DeviceStatus status = snd_owner();
    uint32_t handle;
    uint32_t sent = 0;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(data, byte_count, 1) || !snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    status = snd_sample_begin(byte_count, format, &handle);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }

    while (sent < byte_count && status == CONS32_DEVICE_OK) {
        uint32_t count = byte_count - sent;

        if (count > SND_UPLOAD_LIMIT) {
            count = SND_UPLOAD_LIMIT;
        }
        status = snd_sample_write(handle, sent, data + sent, count);
        sent += count;
    }
    if (status == CONS32_DEVICE_OK) {
        status = snd_sample_commit(handle);
    }
    if (status != CONS32_DEVICE_OK) {
        snd_sample_free(handle);
        return status;
    }
    *out = handle;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_prepare_channel(const SndSamplePlay *play, SndChannelSetup *setup)
{
    SndSample *sample;
    uint32_t points;

    if (!snd_buffer(play, sizeof(*play), 4) ||
        !snd_channel_settings(play->rate, play->volume, play->pan) ||
        (play->flags & ~(SND_SAMPLE_IRQ | SND_SAMPLE_FILTER)) != 0) {
        return CONS32_DEVICE_INVALID;
    }
    sample = find_sample(play->sample);
    if (sample == NULL || sample->state != SND_SLOT_READY) {
        return CONS32_DEVICE_INVALID;
    }
    points = sample->bytes / sample->format;
    if (play->offset >= points || play->length == 0 || play->length > points - play->offset ||
        play->loop_start > play->length ||
        (play->loop_length != 0 &&
         (play->loop_length < 8 || play->loop_length > play->length - play->loop_start))) {
        return CONS32_DEVICE_INVALID;
    }

    setup->sample_slot = play->sample & 63u;
    setup->address = sample->address + play->offset * sample->format;
    setup->control = play->flags | (sample->format == SND_SAMPLE_S16 ? 2u : 0u);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
