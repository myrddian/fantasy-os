/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_SCHEDULE_H
#define CONS32_SND_SCHEDULE_H

#include "internal.h"
#include "mod.h"

#define SND_WAIT_CHECKPOINT_EDGES 0x7fffffffu

typedef struct SndTrackerClock {
    SndEdge origin;
    SndEdge whole;
    uint32_t fraction;
    uint32_t remainder;
    uint32_t bpm;
} SndTrackerClock;

/* Every edge operation permits output to alias an input. */
int32_t snd_edge_compare(const SndEdge *left, const SndEdge *right);
void snd_edge_add(const SndEdge *left, const SndEdge *right, SndEdge *out);
void snd_edge_add_word(SndEdge *edge, uint32_t word);
void snd_edge_subtract(const SndEdge *left, const SndEdge *right, SndEdge *out);
void snd_clock_reset(void);
void snd_clock_sample(SndEdge *out);
void snd_tracker_start(SndTrackerClock *clock, const SndEdge *origin);
void snd_tracker_advance(SndTrackerClock *clock, uint32_t bpm);
void snd_tracker_deadline(const SndTrackerClock *clock, SndEdge *out);

extern ModSong *snd_loaded_mod;
extern uint32_t snd_mod_state;

bool snd_mod_loading(void);
void snd_mod_reset_load(void);
void snd_mod_clear(void);
void snd_mod_free(ModSong *song);
bool snd_mod_due(SndEdge *out);
Cons32DeviceStatus snd_mod_service(void);

int32_t snd_effect_due(SndEdge *out);
Cons32DeviceStatus snd_effect_service(uint32_t index);
void snd_effect_reset(void);

bool snd_clip_due(SndEdge *out);
Cons32DeviceStatus snd_clip_refresh(bool cutoff);
Cons32DeviceStatus snd_clip_service(void);
void snd_clip_reset(void);
bool snd_sample_clip_due(SndEdge *out);
Cons32DeviceStatus snd_sample_clip_refresh(bool cutoff);
Cons32DeviceStatus snd_sample_clip_service(void);
void snd_sample_clip_reset(void);
#if __CONS32_PROFILE__
bool snd_clip_wait_terminal(const SndEdge *deadline, const SndEdge *distance);
uint32_t snd_synth_clip_seq_job(void);
#if SND_SEQ_SAMPLE_CLIP
bool snd_sample_clip_wait(const SndEdge *deadline, const SndEdge *now, Cons32DeviceStatus *status);
#endif
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
