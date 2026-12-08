/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "score.h"

#include <cons32_snd.h>

#define EDGES_PER_MS 16000u

static uint32_t active_cue;

/* Two-step servo chirps, a contact clunk, the belt motor, ratchet, reboot alarm,
 * relay chime and lift fanfare. Event ordinals match *events* in game.lsp. */
typedef struct Cue {
    uint32_t wave, volume, pan, ms, count;
    uint32_t notes[5];
} Cue;

static const Cue cues[] = {
    {SND_VOICE_TRIANGLE, 65, 104, 19, 2, {56, 60}},
    {SND_VOICE_PULSE, 67, 160, 23, 2, {75, 68}},
    {SND_VOICE_SAW, 116, 128, 35, 0, {34}},
    {SND_VOICE_TRIANGLE, 100, 100, 33, 3, {40, 47, 52}},
    {SND_VOICE_PULSE, 85, 156, 24, 4, {54, 66, 53, 65}},
    {SND_VOICE_SAW, 105, 128, 68, 4, {74, 66, 50, 38}},
    {SND_VOICE_TRIANGLE, 146, 146, 60, 4, {76, 83, 88, 95}},
    {SND_VOICE_PULSE, 120, 125, 82, 5, {60, 67, 71, 76, 83}},
};

bool rm_score_effect(int32_t event)
{
    if (event < 0 ||
        (uint32_t)event >= sizeof(cues) / sizeof(cues[0])) {
        return false;
    }
    const Cue *cue = &cues[event];
    SndVoiceSpec patch = {0, 1344, cue->wave, 0x03, 0x74, cue->volume, cue->pan, 0};
    SndSynthEvent events[5];
    SndSynthClip clip = {0};
    clip.events = events;
    clip.capacity = 5;
    uint32_t period = cue->ms * EDGES_PER_MS;
    Cons32DeviceStatus status;
    if (cue->count == 0) {
        snd_voice_freq_note(cue->notes[0], &patch.frequency);
        status = snd_clip_tone_noise(&patch, period, period * 2u, &clip);
    } else {
        status = snd_clip_arpeggio(&patch, cue->notes, cue->count, 1, period, &clip);
    }
    SndEdge now;
    if (status == CONS32_DEVICE_OK && snd_time(&now) == CONS32_DEVICE_OK) {
        if (active_cue != 0) {
            snd_synth_clip_cancel(active_cue);
            active_cue = 0;
        }
        return snd_synth_clip_at(&clip, 1, &now, &active_cue) == CONS32_DEVICE_OK;
    }
    return false;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
