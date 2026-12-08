/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "synth_clip.h"

#include "seq_backend.h"

#include <cons32.h>
#include <stdlib.h>

#if __CONS32_PROFILE__
#define CLIP_ARM_LEAD 1024u
#define CLIP_OPEN_LEAD 160000u
#define WAIT_EDGE 0x20000000u
#define WAIT_TIMED 0x20000005u
#define MOVE 0x10000000u

static bool has_lead(const SndQueuedClip *clip)
{
    SndEdge first = clip->origin;
    SndEdge now;
    SndEdge distance;

    snd_edge_add_word(&first, clip->writes[0].offset);
    snd_clock_sample(&now);
    snd_edge_subtract(&first, &now, &distance);
    return distance.high == 0 && distance.low >= CLIP_OPEN_LEAD && distance.low <= 0x7fffffffu;
}

static bool can_delegate(const SndQueuedClip *clip)
{
    for (uint32_t i = 1; i < clip->count; i++) {
        if (clip->writes[i].offset - clip->writes[i - 1].offset < 2u * CLIP_ARM_LEAD) {
            return false;
        }
    }
    return true;
}

static void encode_list(uint32_t *words, const SndQueuedClip *clip, uint32_t voice)
{
    uint32_t base = (uint32_t)CONS32_VOICE_FREQ(voice);

    for (uint32_t i = 0; i < clip->count; i++, words += 2 * CLIP_TIMED_PAIRS) {
        const SndClipWrite *write = &clip->writes[i];
        uint32_t target = clip->origin.low + write->offset;

        /* The first WAIT uses ordinary grants and leaves the shared timed reservation free. */
        words[0] = WAIT_EDGE;
        words[1] = target - CLIP_ARM_LEAD;
        words[2] = WAIT_TIMED;
        words[3] = target;
        words[4] = MOVE | ((base + write->reg) & 0x0fffffffu);
        words[5] = write->value;
    }
    words[0] = words[1] = 0;
}

uint32_t snd_clip_seq_open(const SndQueuedClip *clip)
{
    if (!snd_seq_available() || !has_lead(clip) || !can_delegate(clip)) {
        return 0;
    }
    uint32_t pairs = clip->count * CLIP_TIMED_PAIRS + 1;
    uint32_t *words = malloc(pairs * 8u);
    if (words == NULL) {
        return 0;
    }
    uint32_t voice = clip->lane & 63u;
    encode_list(words, clip, voice);
    SeqConfig config = {words, pairs, NULL, 0, 0, SEQ_AUTH_SOUND | (1u << (8 + voice)), 0, 0};
    uint32_t job = has_lead(clip) ? snd_seq_open(&config) : 0;
    free(words);
    return job;
}
#else
uint32_t snd_clip_seq_open(const SndQueuedClip *clip)
{
    (void)clip;
    return 0;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
