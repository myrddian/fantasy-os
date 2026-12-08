/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "sample_clip.h"

#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
#include "seq_backend.h"

#include <stdlib.h>

#define SAMPLE_CLIP_OPEN_LEAD 160000u
#define SAMPLE_CLIP_PACKET_LEAD 2048u
#define SAMPLE_CLIP_WAIT_EDGE 0x20000005u

static bool has_lead(const SndQueuedSampleClip *clip)
{
    SndEdge first = clip->origin;
    SndEdge now;
    SndEdge distance;

    snd_edge_add_word(&first, clip->writes[0].offset);
    snd_clock_sample(&now);
    snd_edge_subtract(&first, &now, &distance);
    return distance.high == 0 && distance.low >= SAMPLE_CLIP_OPEN_LEAD &&
           distance.low <= 0x7fffffffu;
}

static uint32_t encode_list(uint32_t *words, const SndQueuedSampleClip *clip)
{
    uint32_t used = 0;
    uint32_t lane = clip->lane - 1u;
    uint32_t cursor = 0;
    while (cursor < clip->count) {
        uint32_t offset = clip->writes[cursor].offset;
        if (cursor != 0 && offset - clip->writes[cursor - 1].offset < SAMPLE_CLIP_PACKET_LEAD) {
            return 0;
        }
        words[used++] = SAMPLE_CLIP_WAIT_EDGE;
        words[used++] = clip->origin.low + offset;
        uint32_t header = used;
        used += 2;
        do {
            const SndSampleWrite *write = &clip->writes[cursor++];
            words[used++] = SEQ_SAMPLE_STORE | (lane << 25) | (write->reg << 22) | write->value;
        } while (cursor < clip->count && clip->writes[cursor].offset == offset);
        words[header] = SEQ_SAMPLE_BATCH | (used - header - 2u);
        words[header + 1] = 0;
        if (used & 1u) {
            words[used++] = 0;
        }
    }
    words[used++] = 0;
    words[used++] = 0;
    return used / 2u;
}

uint32_t snd_sample_clip_seq_open(const SndQueuedSampleClip *clip)
{
    if (!has_lead(clip) || !snd_seq_sample_available()) {
        return 0;
    }
    /* Each event is one write, with at most a WAIT, header and padding per write. */
    uint32_t *words = malloc((clip->count * 6u + 2u) * sizeof(*words));
    if (words == NULL) {
        return 0;
    }
    uint32_t pairs = encode_list(words, clip);
    uint32_t mask = 1u << (clip->lane - 1u);
    const SeqConfig config = {words, pairs, NULL, 0, 0,
                              SEQ_AUTH_SOUND | (mask << SEQ_AUTH_SAMPLE_SHIFT), 0, 0};
    uint32_t job = pairs != 0 && has_lead(clip) ? snd_seq_open(&config) : 0;
    free(words);
    return job;
}
#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
