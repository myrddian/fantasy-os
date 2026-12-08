/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SOUND_PCM_H
#define CONS32_SOUND_PCM_H

#include "cons32_devices.h"

#include <stdbool.h>

#define SOUND_PCM_WORDS 256u
#define SOUND_PCM_OFFSET CONS32_SEQ_DEVICE_OFFSET

uint32_t sound_pcm_sample(const uint8_t *state);
uint32_t sound_pcm_occupancy(const uint8_t *state);
uint32_t sound_pcm_underruns(const uint8_t *state);
bool sound_pcm_state_valid(const uint8_t *state, bool stream_bound);
bool sound_pcm_due(const uint8_t *state);
bool sound_pcm_push(uint8_t *state, uint32_t packed);
uint32_t sound_pcm_pop(uint8_t *state);
void sound_pcm_miss(uint8_t *state);
/* Clear ingress for STOP or a new stream without touching the sample counter. */
void sound_pcm_clear(uint8_t *state);
void sound_pcm_advance(uint8_t *state);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
