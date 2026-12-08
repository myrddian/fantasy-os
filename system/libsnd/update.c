/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "mod_sequence.h"

#define UPDATE_EVENTS 32u
#define EVENT_NONE (-4)
#define EVENT_SAMPLE_CLIP (-3)
#define EVENT_CLIP (-2)
#define EVENT_MOD (-1)

static int32_t next_event(SndEdge *out)
{
    SndEdge candidate;
    int32_t index = snd_effect_due(out);
    if (index < 0) {
        index = EVENT_NONE;
    }

    if (snd_mod_due(&candidate) && (index == EVENT_NONE || snd_edge_compare(&candidate, out) <= 0)) {
        *out = candidate;
        index = EVENT_MOD;
    }
    if (snd_clip_due(&candidate) && (index == EVENT_NONE || snd_edge_compare(&candidate, out) < 0)) {
        *out = candidate;
        index = EVENT_CLIP;
    }
    if (snd_sample_clip_due(&candidate) &&
        (index == EVENT_NONE || snd_edge_compare(&candidate, out) < 0)) {
        *out = candidate;
        index = EVENT_SAMPLE_CLIP;
    }
    return index;
}

static Cons32DeviceStatus service_event(int32_t event)
{
    if (event == EVENT_MOD) {
        return snd_mod_service();
    }
    if (event == EVENT_SAMPLE_CLIP) {
        return snd_sample_clip_service();
    }
    return event == EVENT_CLIP ? snd_clip_service() : snd_effect_service(event);
}

Cons32DeviceStatus snd_next_deadline(SndEdge *out)
{
    Cons32DeviceStatus status = snd_owner();
    SndEdge deadline;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    if (next_event(&deadline) == EVENT_NONE) {
        return CONS32_DEVICE_PENDING;
    }
    *out = deadline;
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_update(void)
{
    Cons32DeviceStatus status = snd_owner();
    SndEdge now;
    SndEdge deadline;
    int32_t event;

    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    status = snd_clip_refresh(false);
#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
    Cons32DeviceStatus sample_status = snd_sample_clip_refresh(false);
    if (status == CONS32_DEVICE_OK) {
        status = sample_status;
    }
#endif
    snd_clock_sample(&now);
#if SND_SEQ_MOD
    snd_mod_seq_refresh(&now);
#endif
    event = next_event(&deadline);
    for (uint32_t count = 0;
         count < UPDATE_EVENTS && event != EVENT_NONE && snd_edge_compare(&deadline, &now) <= 0;
         count++) {
        Cons32DeviceStatus result = service_event(event);

        if (status == CONS32_DEVICE_OK) {
            status = result;
        }
        event = next_event(&deadline);
    }
    if (status == CONS32_DEVICE_OK && event != EVENT_NONE &&
        snd_edge_compare(&deadline, &now) <= 0) {
        return CONS32_DEVICE_PENDING;
    }
    return status;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
