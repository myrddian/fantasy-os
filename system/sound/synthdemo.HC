/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>

#define BEAT_TICKS 15
#define BEATS 200
#define CTRL_C 3

static U32 Voices[8];
static SndVoiceSpec Specs[8] = {
    {0, 0, SND_VOICE_SAW, 0x05, 0x94, 80, 128, 1},
    {0, 0, SND_VOICE_SAW, 0x25, 0x74, 49, 128, 1},
    {0, 0, SND_VOICE_PULSE, 0x14, 0x83, 70, 192, 0},
    {0, 0, 0, 0x56, 0x17, 0, 192, 0},
    {0, 0, SND_VOICE_NOISE, 0x00, 0x02, 70, 128, 0},
    {0, 0, SND_VOICE_SAW | SND_VOICE_SYNC, 0x24, 0x64, 48, 64, 0},
    {0, 0, SND_VOICE_TRIANGLE | SND_VOICE_SYNC, 0x25, 0x54, 36, 170, 0},
    {0, 0, SND_VOICE_TRIANGLE | SND_VOICE_RING, 0x06, 0x04, 50, 219, 0},
};

// Preserve the score's round-down phase increments.
static U32 Pitch(U32 hz)
{
    return 380 * hz + 19216 * hz / 44100;
}

static I32 SetUpVoices()
{
    Specs[4].frequency = Pitch(164);
    for (U32 voice = 0; voice < 8; voice++) {
        I32 status = snd_voice_reserve(voice, &Voices[voice]);

        if (status == 0) {
            status = snd_voice_configure(Voices[voice], &Specs[voice]);
        }
        if (status != 0) {
            return status;
        }
    }
    return snd_set_filter(240, 5, SND_FILTER_LOW);
}

static U0 StartBeat(U32 beat)
{
    static const U16 bass[8] = {65, 65, 55, 55, 58, 58, 49, 49};
    static const U16 lead[16] = {
        262, 311, 392, 349, 330, 294, 262, 196,
        233, 294, 349, 392, 440, 392, 294, 196,
    };
    U32 root = bass[(beat / 2) % 8];
    U32 note = lead[beat % 16];

    Specs[0].frequency = Pitch(root);
    Specs[1].frequency = Pitch(2 * root + 1);
    Specs[2].frequency = Pitch(note);
    Specs[5].frequency = Pitch(note * 3 / 2);
    Specs[6].frequency = Pitch(note / 2 + 1);
    Specs[7].frequency = Pitch(note * 2 + 19);
    for (U32 voice = 0; voice < 8; voice++) {
        snd_voice_configure(Voices[voice], &Specs[voice]);
        if (voice < 7 || beat % 4 == 0) {
            snd_voice_gate(Voices[voice], 1);
        }
    }
}

static U0 ReleaseBeat()
{
    for (U32 voice = 0; voice < 8; voice++) {
        snd_voice_gate(Voices[voice], 0);
    }
}

I32 main()
{
    if (snd_init() != 0) {
        "synthdemo: sound device busy\n";
        return 1;
    }
    if (SetUpVoices() != 0) {
        snd_shutdown();
        return 1;
    }
    "Synth demo. Ctrl-C stops playback.\n";
    for (U32 tick = 0; tick < BEATS * BEAT_TICKS; tick++) {
        U32 sweep = tick % 128;
        SndVoiceState modulation;

        if (KeyAvail() && GetChar() == CTRL_C) {
            break;
        }
        if (tick % BEAT_TICKS == 0) {
            StartBeat(tick / BEAT_TICKS);
        } else if (tick % BEAT_TICKS == 11) {
            ReleaseBeat();
        }
        snd_set_filter(240 + 19 * (sweep > 64 ? 128 - sweep : sweep), 5, SND_FILTER_LOW);
        if (snd_voice_inspect(Voices[3], &modulation) == 0) {
            Specs[2].pulse_width = 700 + 10 * modulation.envelope;
            snd_voice_configure(Voices[2], &Specs[2]);
        }
        TaskSleep(10);
    }
    snd_shutdown();
    return 0;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
