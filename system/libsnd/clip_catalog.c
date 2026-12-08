/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#define CLIP_LAST_EDGE 0x7fffffffu
#define VOICE_FREQUENCY_MAX 0xffffffu
#define VOICE_PULSE_MAX 0xfffu
#define VOICE_WAVE_MASK 0xf0u

/* The caller's spans have already passed snd_buffer. */
static bool overlaps(const void *first, uint32_t first_bytes, const void *second,
                     uint32_t second_bytes)
{
    uint32_t a = (uint32_t)first;
    uint32_t b = (uint32_t)second;

    return a < b + second_bytes && b < a + first_bytes;
}

static Cons32DeviceStatus clip_storage(SndSynthClip *out, uint32_t count)
{
    uint32_t bytes = count * sizeof(SndSynthEvent);

    if (!snd_buffer(out, sizeof(*out), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    if (out->capacity < count) {
        return CONS32_DEVICE_NO_SPACE;
    }
    if (!snd_buffer(out->events, bytes, 4) || overlaps(out, sizeof(*out), out->events, bytes)) {
        return CONS32_DEVICE_INVALID;
    }
    return CONS32_DEVICE_OK;
}

static bool clip_ticks(uint32_t tick_edges, uint32_t count)
{
    return tick_edges != 0 && count <= CLIP_LAST_EDGE / tick_edges;
}

static void finish_clip(SndSynthClip *out, const SndVoiceSpec *voice, uint32_t count, uint32_t end)
{
    out->events[count - 1] = (SndSynthEvent){end, SND_SYNTH_GATE, 0};
    out->voice = *voice;
    out->count = count;
}

Cons32DeviceStatus snd_clip_arpeggio(const SndVoiceSpec *voice, const uint32_t *notes,
                                    uint32_t note_count, uint32_t repeats,
                                    uint32_t tick_edges, SndSynthClip *out)
{
    if (!snd_valid_voice(voice) || note_count < 2 || note_count > SND_SYNTH_CLIP_MAX_EVENTS ||
        repeats == 0 || repeats > SND_SYNTH_CLIP_MAX_EVENTS / note_count ||
        !snd_buffer(notes, note_count * sizeof(*notes), 4)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t count = note_count * repeats;
    if (!clip_ticks(tick_edges, count)) {
        return CONS32_DEVICE_INVALID;
    }
    for (uint32_t index = 0; index < note_count; index++) {
        if (notes[index] >= 128) {
            return CONS32_DEVICE_INVALID;
        }
    }
    Cons32DeviceStatus status = clip_storage(out, count);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    if (overlaps(out->events, count * sizeof(*out->events), notes, note_count * sizeof(*notes))) {
        return CONS32_DEVICE_INVALID;
    }
    SndVoiceSpec start = *voice;
    snd_voice_freq_note(notes[0], &start.frequency);
    for (uint32_t tick = 1; tick < count; tick++) {
        uint32_t frequency;
        snd_voice_freq_note(notes[tick % note_count], &frequency);
        out->events[tick - 1] = (SndSynthEvent){tick * tick_edges, SND_SYNTH_FREQUENCY, frequency};
    }
    finish_clip(out, &start, count, count * tick_edges);
    return CONS32_DEVICE_OK;
}

static Cons32DeviceStatus sweep(const SndVoiceSpec *voice, uint32_t target, uint32_t steps,
                               uint32_t tick_edges, uint32_t kind, SndSynthClip *out)
{
    bool pulse = kind == SND_SYNTH_PULSE_WIDTH;
    uint32_t limit = pulse ? VOICE_PULSE_MAX : VOICE_FREQUENCY_MAX;
    if (!snd_valid_voice(voice) || target > limit || steps == 0 ||
        steps >= SND_SYNTH_CLIP_MAX_EVENTS || !clip_ticks(tick_edges, steps + 1) ||
        (pulse && (voice->control & VOICE_WAVE_MASK) != SND_VOICE_PULSE)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t count = steps + 1;
    Cons32DeviceStatus status = clip_storage(out, count);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    SndVoiceSpec start = *voice;
    uint32_t base = pulse ? start.pulse_width : start.frequency;
    bool rising = target >= base;
    uint32_t difference = rising ? target - base : base - target;
    for (uint32_t tick = 1; tick <= steps; tick++) {
        /* 254 times the maximum 24-bit frequency still fits in a uint32_t. */
        uint32_t amount = difference * tick / steps;
        uint32_t value = rising ? base + amount : base - amount;
        out->events[tick - 1] = (SndSynthEvent){tick * tick_edges, kind, value};
    }
    finish_clip(out, &start, count, count * tick_edges);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_clip_portamento(const SndVoiceSpec *voice, uint32_t target_frequency,
                                      uint32_t steps, uint32_t tick_edges, SndSynthClip *out)
{
    return sweep(voice, target_frequency, steps, tick_edges, SND_SYNTH_FREQUENCY, out);
}

Cons32DeviceStatus snd_clip_pulse_sweep(const SndVoiceSpec *voice, uint32_t target_width,
                                       uint32_t steps, uint32_t tick_edges, SndSynthClip *out)
{
    return sweep(voice, target_width, steps, tick_edges, SND_SYNTH_PULSE_WIDTH, out);
}

static uint32_t modulation_value(uint32_t kind, uint32_t base, uint32_t depth, uint32_t quarter)
{
    if (kind == SND_SYNTH_VOLUME) {
        uint32_t attenuation = quarter == 2 ? depth : (quarter & 1u) * (depth / 2u);
        return base - attenuation;
    }
    if (quarter == 1) {
        return base + depth;
    }
    return quarter == 3 ? base - depth : base;
}

static Cons32DeviceStatus modulate(const SndVoiceSpec *voice, uint32_t depth, uint32_t cycles,
                                  uint32_t tick_edges, uint32_t kind, SndSynthClip *out)
{
    if (!snd_valid_voice(voice) || depth == 0 || cycles == 0 ||
        cycles > SND_SYNTH_CLIP_MAX_EVENTS / 4u || !clip_ticks(tick_edges, 4u * cycles)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t base = kind == SND_SYNTH_VOLUME ? voice->volume : voice->frequency;
    if (depth > base || (kind == SND_SYNTH_FREQUENCY && depth > VOICE_FREQUENCY_MAX - base)) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t count = cycles * 4;
    Cons32DeviceStatus status = clip_storage(out, count);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    SndVoiceSpec start = *voice;
    for (uint32_t tick = 1; tick < count; tick++) {
        uint32_t value = modulation_value(kind, base, depth, tick % 4u);
        out->events[tick - 1] = (SndSynthEvent){tick * tick_edges, kind, value};
    }
    finish_clip(out, &start, count, count * tick_edges);
    return CONS32_DEVICE_OK;
}

Cons32DeviceStatus snd_clip_vibrato(const SndVoiceSpec *voice, uint32_t depth,
                                   uint32_t cycles, uint32_t tick_edges, SndSynthClip *out)
{
    return modulate(voice, depth, cycles, tick_edges, SND_SYNTH_FREQUENCY, out);
}

Cons32DeviceStatus snd_clip_tremolo(const SndVoiceSpec *voice, uint32_t depth,
                                   uint32_t cycles, uint32_t tick_edges, SndSynthClip *out)
{
    return modulate(voice, depth, cycles, tick_edges, SND_SYNTH_VOLUME, out);
}

Cons32DeviceStatus snd_clip_tone_noise(const SndVoiceSpec *voice, uint32_t switch_edges,
                                      uint32_t duration_edges, SndSynthClip *out)
{
    if (!snd_valid_voice(voice) || switch_edges == 0 || switch_edges >= duration_edges ||
        duration_edges > CLIP_LAST_EDGE) {
        return CONS32_DEVICE_INVALID;
    }
    uint32_t wave = voice->control & VOICE_WAVE_MASK;
    if (wave == 0 || wave == SND_VOICE_NOISE) {
        return CONS32_DEVICE_INVALID;
    }
    Cons32DeviceStatus status = clip_storage(out, 2);
    if (status != CONS32_DEVICE_OK) {
        return status;
    }
    SndVoiceSpec start = *voice;
    out->events[0] = (SndSynthEvent){switch_edges, SND_SYNTH_WAVE, SND_VOICE_NOISE};
    finish_clip(out, &start, 2, duration_edges);
    return CONS32_DEVICE_OK;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
