/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

uint32_t snd_handle(uint32_t kind, uint32_t index, uint32_t generation)
{
    return (generation << 8) | (kind << 6) | index;
}

int32_t snd_handle_index(uint32_t kind, uint32_t handle, uint32_t limit)
{
    uint32_t index = handle & 63u;
    uint32_t generation = handle >> 8;

    if (index >= limit || ((handle >> 6) & 3u) != kind ||
        generation == 0 || generation > SND_GEN_MAX) {
        return -1;
    }
    return (int32_t)index;
}

int32_t snd_lane_find(const SndLane *lanes, uint32_t kind, uint32_t handle)
{
    int32_t index = snd_handle_index(kind, handle, SND_CHANNELS);

    if (index >= 0 && lanes[index].role != SND_LANE_FREE && lanes[index].generation == handle >> 8) {
        return index;
    }
    return -1;
}

int32_t snd_lane_choose(const SndLane *lanes, uint32_t priority)
{
    int32_t best = -1;

    for (uint32_t index = 0; index < SND_CHANNELS; index++) {
        const SndLane *lane = &lanes[index];

        if (lane->generation == SND_GEN_MAX) {
            continue;
        }
        if (lane->role == SND_LANE_FREE) {
            return (int32_t)index;
        }
        if ((lane->role == SND_LANE_EFFECT || lane->role == SND_LANE_CLIP) &&
            lane->priority < priority &&
            (best < 0 || lane->priority < lanes[best].priority ||
             (lane->priority == lanes[best].priority && lane->age < lanes[best].age))) {
            best = (int32_t)index;
        }
    }
    return best;
}

void snd_lane_retire(SndLane *lanes, uint32_t index)
{
    uint32_t age = lanes[index].age;

    if (lanes[index].role == SND_LANE_FREE) {
        return;
    }
    lanes[index].role = SND_LANE_FREE;
    for (uint32_t other = 0; other < SND_CHANNELS; other++) {
        if (lanes[other].role != SND_LANE_FREE && lanes[other].age > age) {
            lanes[other].age--;
        }
    }
}

void snd_lane_claim(SndLane *lanes, uint32_t index, uint32_t role, uint32_t priority)
{
    uint32_t age = 0;

    snd_lane_retire(lanes, index);
    for (uint32_t other = 0; other < SND_CHANNELS; other++) {
        if (lanes[other].role != SND_LANE_FREE) {
            age++;
        }
    }
    lanes[index].generation++;
    lanes[index].age = age;
    lanes[index].priority = priority;
    lanes[index].role = role;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
