/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#define RESULT ((volatile uint32_t *)0x1100u)
#define EVENTS ((volatile uint32_t *)0x1200u)
#define MAX_EVENTS 192u
#define TICK_50 320000u
#define TICK_60 266667u
#define TICK_200 80000u

enum { READY = 1, RUNNING = 2, DONE = 3, FAILED = 4 };
enum { PHASE, LINE, COUNT, END, SETUP, SERVICE, CALLS, CATALOG, INITIAL_SERVICE, RESULT_WORDS };

#define REQUIRE(test) do {                   \
    if (!(test)) {                           \
        if (RESULT[LINE] == 0) {             \
            RESULT[LINE] = __LINE__;         \
        }                                    \
        return false;                        \
    }                                        \
} while (0)

static SndSynthEvent events[MAX_EVENTS];
static SndSynthClip clip;

static Cons32DeviceStatus build_effect(const char *effect)
{
    static const uint32_t chord[] = {60, 64, 67};
    SndVoiceSpec voice = {99538, 0x180, SND_VOICE_SAW, 0, 0xf0, 160, 0, 0};
    clip.events = events;
    clip.capacity = MAX_EVENTS;
    if (strcmp(effect, "arp") == 0) {
        return snd_clip_arpeggio(&voice, chord, 3, 40, TICK_50, &clip);
    }
    if (strcmp(effect, "vibrato") == 0) {
        return snd_clip_vibrato(&voice, 12442, 16, TICK_60, &clip);
    }
    bool delayed = strcmp(effect, "vibrato-led") == 0;
    if (delayed || strcmp(effect, "vibrato-fast") == 0) {
        Cons32DeviceStatus status = snd_clip_vibrato(&voice, 12442, 12, TICK_200, &clip);
        if (delayed && status == CONS32_DEVICE_OK) {
            for (uint32_t i = 0; i < clip.count; i++) {
                events[i].offset += TICK_50;
            }
        }
        return status;
    }
    if (strcmp(effect, "glide") == 0) {
        return snd_clip_portamento(&voice, 199074, 48, TICK_50, &clip);
    }
    if (strcmp(effect, "pwm") == 0) {
        voice.control = SND_VOICE_PULSE;
        return snd_clip_pulse_sweep(&voice, 0xe80, 48, TICK_50, &clip);
    }
    if (strcmp(effect, "tremolo") == 0) {
        return snd_clip_tremolo(&voice, 128, 16, TICK_50, &clip);
    }
    if (strcmp(effect, "tone-noise") == 0) {
        return snd_clip_tone_noise(&voice, 6 * TICK_50, 14 * TICK_50, &clip);
    }
    return CONS32_DEVICE_INVALID;
}

static bool trace_event(const SndSynthEvent *event, uint32_t *control, uint32_t word)
{
    uint32_t address, value = event->value;
    switch (event->kind) {
    case SND_SYNTH_FREQUENCY:
        address = (uint32_t)CONS32_VOICE_FREQ(0);
        break;
    case SND_SYNTH_PULSE_WIDTH:
        address = (uint32_t)CONS32_VOICE_PULSE_WIDTH(0);
        break;
    case SND_SYNTH_VOLUME:
        address = (uint32_t)CONS32_VOICE_VOLUME(0);
        break;
    case SND_SYNTH_WAVE:
        *control = (*control & ~0xf0u) | value;
        address = (uint32_t)CONS32_VOICE_CONTROL(0);
        value = *control;
        break;
    case SND_SYNTH_GATE:
        *control = (*control & ~1u) | value;
        address = (uint32_t)CONS32_VOICE_CONTROL(0);
        value = *control;
        break;
    default:
        REQUIRE(false);
        return false;
    }
    EVENTS[word + 1] = address;
    EVENTS[word + 2] = value;
    return true;
}

static bool record_clip(uint32_t origin)
{
    REQUIRE(clip.count > 0 && clip.count <= MAX_EVENTS);
    uint32_t control = clip.voice.control | 1u;
    uint32_t previous = 0;
    for (uint32_t i = 0; i < clip.count; i++) {
        const SndSynthEvent *event = &events[i];
        REQUIRE(event->offset > previous);
        EVENTS[3 * i] = origin + event->offset;
        REQUIRE(trace_event(event, &control, 3 * i));
        previous = event->offset;
    }
    RESULT[END] = origin + previous;
    RESULT[COUNT] = clip.count;
    return true;
}

static bool service(void)
{
    for (;;) {
        SndEdge deadline;
        Cons32DeviceStatus status = snd_next_deadline(&deadline);
        if (status == CONS32_DEVICE_PENDING) {
            return true;
        }
        REQUIRE(status == CONS32_DEVICE_OK);
        status = snd_wait(&deadline);
        REQUIRE(status == CONS32_DEVICE_OK || status == CONS32_DEVICE_PENDING);
        uint32_t start = TimeEdges();
        status = snd_update();
        uint32_t elapsed = TimeEdges() - start;
        REQUIRE(status == CONS32_DEVICE_OK || status == CONS32_DEVICE_PENDING);
        if (RESULT[CALLS] == 0) {
            RESULT[INITIAL_SERVICE] = elapsed;
        } else {
            RESULT[SERVICE] += elapsed;
        }
        RESULT[CALLS]++;
    }
}

static bool play(const char *effect)
{
    REQUIRE(snd_init() == CONS32_DEVICE_OK && snd_set_master(190, 190) == CONS32_DEVICE_OK);
    RESULT[PHASE] = READY;
    while ((*CONS32_MAILBOX_STATUS & 1u) == 0) {
    }
    uint32_t epoch = *CONS32_MAILBOX_RECEIVE;
    RESULT[PHASE] = RUNNING;
    uint32_t start = TimeEdges();
    REQUIRE(build_effect(effect) == CONS32_DEVICE_OK);
    RESULT[CATALOG] = TimeEdges() - start;
    REQUIRE(record_clip(epoch));
    SndEdge origin = {epoch, 0};
    uint32_t handle;
    start = TimeEdges();
    REQUIRE(snd_synth_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_OK);
    RESULT[SETUP] = TimeEdges() - start;
    REQUIRE(service() && snd_shutdown() == CONS32_DEVICE_OK);
    return true;
}

int main(int argc, char **argv)
{
    for (uint32_t i = 0; i < RESULT_WORDS; i++) {
        RESULT[i] = 0;
    }
    uint32_t irq = *CONS32_IRQ_ENABLE;
    if (argc == 3 && strcmp(argv[2], "cpu") == 0) {
        *CONS32_IRQ_ENABLE = irq & ~(1u << 8);
    }
    bool ok = argc == 3 && play(argv[1]);
    *CONS32_IRQ_ENABLE = irq;
    RESULT[PHASE] = ok ? DONE : FAILED;
    return ok ? 0 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
