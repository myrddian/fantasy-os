#ifndef CONS32_SND_MOD_SEQUENCE_H
#define CONS32_SND_MOD_SEQUENCE_H

#include "schedule.h"

#if SND_SEQ_MOD
bool snd_mod_seq_queue(const ModSong *song, const SndTrackerClock *clock, const SndEdge *next);
bool snd_mod_seq_due(SndEdge *out);
uint32_t snd_mod_seq_job(void);
bool snd_mod_seq_wait(const SndEdge *deadline, const SndEdge *distance);
void snd_mod_seq_refresh(const SndEdge *now);
bool snd_mod_seq_reconcile(ModSong *song, SndTrackerClock *clock, SndEdge *next);
void snd_mod_seq_position(SndModPosition *out);
void snd_mod_seq_rearm(void);
void snd_mod_seq_reset(void);
void snd_mod_quiesce(void);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
