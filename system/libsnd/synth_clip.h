/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_SYNTH_CLIP_H
#define CONS32_SND_SYNTH_CLIP_H

#include "schedule.h"

#define CLIP_TIMED_PAIRS 3u
#define CLIP_READY_GRACE 12u

typedef struct SndClipWrite {
    uint32_t offset, reg, value;
} SndClipWrite;

typedef struct SndQueuedClip {
    SndVoiceSpec voice;
    SndEdge origin, reconcile;
    SndClipWrite writes[SND_SYNTH_CLIP_MAX_EVENTS];
    uint32_t handle, generation, priority, lane, job, cursor, count;
} SndQueuedClip;

bool snd_clip_resolve(const SndSynthEvent *event, uint32_t *control, SndClipWrite *write);
uint32_t snd_clip_seq_open(const SndQueuedClip *clip);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
