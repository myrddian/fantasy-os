/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SND_SEQ_BACKEND_H
#define CONS32_SND_SEQ_BACKEND_H

#include "../../kernel/seq_abi.h"
#include "internal.h"

bool snd_seq_available(void);
uint32_t snd_seq_open(const SeqConfig *config);
void snd_seq_close(uint32_t handle);
bool snd_seq_status(uint32_t handle, SeqStatusInfo *out);
#if __CONS32_PROFILE__
int32_t snd_seq_wait_result(uint32_t handle, uint32_t timeout_ms);
bool snd_seq_wait_terminal(uint32_t handle, uint32_t timeout_ms);
bool snd_seq_sample_available(void);
bool snd_seq_stop_sample(uint32_t handle, SeqStatusInfo *out);
bool snd_seq_terminal(uint32_t handle);
#endif
#if SND_SEQ_RESIDENT_TRIAL
bool snd_seq_data(uint32_t handle, uint32_t **data, uint32_t bytes);
bool snd_seq_publish(uint32_t handle, uint32_t tail);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
