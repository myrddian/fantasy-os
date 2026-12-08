/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include <cons32.h>
#include <cons32_snd.h>
#include <kernel.h>
#include <string.h>

#include "../../../../kernel/seq_abi.h"

#define OK CONS32_DEVICE_OK
#define CHECK(test) do { if (!(test)) { Print("snd-clip line %d\n", __LINE__); return false; } } while (0)

static const SndVoiceSpec patch = {12000, 0x600, SND_VOICE_PULSE, 0, 0xf0, 128, 128, 0};
static SndSynthEvent events[] = {{320000, SND_SYNTH_FREQUENCY, 36000},
                                 {1280000, SND_SYNTH_GATE, 0}};

static SndEdge after(SndEdge start, uint32_t delta)
{
    SndEdge result = {start.low + delta, start.high + (start.low + delta < start.low)};
    return result;
}

static bool reject_invalid(void)
{
    SndEdge origin;
    SndSynthClip clip = {patch, events, 2, 2};
    uint32_t handle = 0x12345678u;

    CHECK(snd_time(&origin) == OK);
    events[1] = (SndSynthEvent){320000, SND_SYNTH_GATE, 0};
    CHECK(snd_synth_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[1] = (SndSynthEvent){1280000, SND_SYNTH_VOLUME, 0};
    CHECK(snd_synth_clip_at(&clip, 0, &origin, &handle) == CONS32_DEVICE_INVALID);
    events[1] = (SndSynthEvent){1280000, SND_SYNTH_GATE, 0};
    CHECK(handle == 0x12345678u && snd_next_deadline(&origin) == CONS32_DEVICE_PENDING);
    return true;
}

static bool start_and_check(SndEdge *origin, uint32_t *handle, bool delegated)
{
    SndSynthClip clip = {patch, events, 2, 2};
    uint32_t other = 0x12345678u;

    CHECK(snd_time(origin) == OK);
    *origin = after(*origin, 320000);
    CHECK(snd_synth_clip_at(&clip, 0, origin, handle) == OK);
    CHECK(snd_synth_clip_at(&clip, 0, origin, &other) == CONS32_DEVICE_BUSY);
    CHECK(other == 0x12345678u);
    events[0].value = 65000;
    CHECK(snd_wait(origin) == OK && snd_update() == OK);
    CHECK(*CONS32_VOICE_FREQ(0) == 12000u);
    SndEdge first = after(*origin, 328000);
    CHECK(snd_wait(&first) == OK);
    CHECK(*CONS32_VOICE_FREQ(0) == (delegated ? 36000u : 12000u));
    CHECK(snd_update() == OK && *CONS32_VOICE_FREQ(0) == 36000u);
    events[0].value = 36000;
    return true;
}

static bool replace_after_prefix(bool steal, bool delegated)
{
    SndEdge origin;
    uint32_t handle, replacement, reserved[7];

    CHECK(start_and_check(&origin, &handle, delegated));
    if (steal) {
        for (uint32_t index = 1; index < 8; index++) {
            CHECK(snd_voice_reserve(index, &reserved[index - 1]) == OK);
        }
    } else {
        CHECK(snd_synth_clip_cancel(handle) == OK);
    }
    CHECK(snd_voice_start(&patch, 1, &replacement) == OK && (replacement & 63u) == 0);
    CHECK(snd_synth_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    SndEdge end = after(origin, 1320000);
    CHECK(snd_wait(&end) == OK && snd_update() == OK);
    CHECK(*CONS32_VOICE_FREQ(0) == 12000 && *CONS32_VOICE_CONTROL(0) == (SND_VOICE_PULSE | 1u));
    CHECK(snd_voice_stop(replacement) == OK);
    if (steal) {
        for (uint32_t index = 0; index < 7; index++) {
            CHECK(snd_voice_stop(reserved[index]) == OK);
        }
    }
    return true;
}

static bool recover_after_overlap(void)
{
    typedef int32_t (*OpenFn)(const SeqConfig *config);
    typedef int32_t (*CloseFn)(uint32_t handle);
    SndSynthEvent sequence[] = {{320000, SND_SYNTH_FREQUENCY, 36000},
                                {760000, SND_SYNTH_FREQUENCY, 48000},
                                {1280000, SND_SYNTH_GATE, 0}};
    SndSynthClip clip = {patch, sequence, 3, 3};
    SndEdge origin;
    uint32_t handle;

    CHECK(snd_time(&origin) == OK);
    origin = after(origin, 320000);
    CHECK(snd_synth_clip_at(&clip, 0, &origin, &handle) == OK);
    CHECK(snd_wait(&origin) == OK && snd_update() == OK);
    SndEdge prefix = after(origin, 332000);
    CHECK(snd_wait(&prefix) == OK && *CONS32_VOICE_FREQ(0) == 36000u);

    OpenFn open = (OpenFn)SymLookup("SeqOpen");
    CloseFn close_job = (CloseFn)SymLookup("SeqClose");
    const uint32_t blocker[] = {0x20000005u, origin.low + 1120000u,
                                0x1005b440u, 8000, 0, 0};
    SeqConfig config = {blocker, 3, NULL, 0, 0, SEQ_AUTH_SOUND | (1u << 9), 0, 0};
    CHECK(open != NULL && close_job != NULL);
    int32_t job = open(&config);
    CHECK(job > 0);

    /* The next ordinary effect falls before the clip's expected end, but its
     * wait must still wake on the failed timed job and recover the suffix. */
    const SndEffectStep steps[] = {{0, 12000, 96, 1}, {240000, 12000, 96, 0}};
    SndEdge earlier = after(origin, 1220000);
    uint32_t effect;
    CHECK(snd_effect_synth_at(&patch, steps, 2, 0, &earlier, &effect) == OK);
    SndEdge next;
    CHECK(snd_next_deadline(&next) == OK && next.low == earlier.low && next.high == earlier.high);
    CHECK(snd_wait(&next) == CONS32_DEVICE_PENDING);
    CHECK(*CONS32_VOICE_FREQ(0) == 36000u && snd_update() == OK);
    SndEdge suffix = after(origin, 900000);
    CHECK(snd_wait(&suffix) == OK && snd_update() == OK && *CONS32_VOICE_FREQ(0) == 48000u);
    CHECK(close_job((uint32_t)job) == 0);
    SndEdge end = after(origin, 1320000);
    CHECK(snd_wait(&end) == OK && snd_update() == OK);
    CHECK((*CONS32_VOICE_CONTROL(0) & 1u) == 0 && snd_synth_clip_cancel(handle) == CONS32_DEVICE_INVALID);
    return true;
}

int main(int argc, char **argv)
{
    uint32_t irq = *CONS32_IRQ_ENABLE;
    bool force_cpu = argc > 1 && strcmp(argv[1], "cpu") == 0;
    if (force_cpu) {
        *CONS32_IRQ_ENABLE = irq & ~(1u << 8);
    }
    bool delegated = !force_cpu && (irq & (1u << 8)) != 0;
    bool ok = snd_init() == OK && reject_invalid() && replace_after_prefix(false, delegated) &&
              replace_after_prefix(true, delegated) && (!delegated || recover_after_overlap()) &&
              snd_shutdown() == OK;
    *CONS32_IRQ_ENABLE = irq;
    if (ok) {
        Print("snd-clip lifecycle passed\n");
    }
    return ok ? 85 : 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
