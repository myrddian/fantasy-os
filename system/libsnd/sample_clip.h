/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_SAMPLE_CLIP_H
#define CONS32_SND_SAMPLE_CLIP_H

#include "schedule.h"

#define SAMPLE_CLIP_FINISH_GRACE 128u

enum {
    SAMPLE_CLIP_RATE_REG = 4,
    SAMPLE_CLIP_VOLUME_REG,
    SAMPLE_CLIP_PAN_REG,
    SAMPLE_CLIP_CONTROL_REG
};

typedef struct SndSampleWrite {
    uint32_t offset, reg, value;
} SndSampleWrite;

typedef struct SndQueuedSampleClip {
    SndSamplePlay play;
    SndChannelSetup setup;
    SndEdge origin, finish;
    SndSampleWrite writes[SND_SAMPLE_CLIP_MAX_EVENTS];
    uint32_t handle, generation, priority, lane, job, cursor, count, batches;
    uint32_t wait_reported[3];
} SndQueuedSampleClip;

#if SND_SEQ_SAMPLE_CLIP && __CONS32_PROFILE__
uint32_t snd_sample_clip_seq_open(const SndQueuedSampleClip *clip);
Cons32DeviceStatus snd_sample_clip_wait_jobs(SndQueuedSampleClip *clip, const SndEdge *deadline,
                                             const SndEdge *start);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
