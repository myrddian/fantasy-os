/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SNAPSHOT_LIST_H
#define CONS32_SNAPSHOT_LIST_H

#include "cpu_state.h"

enum { SNAPSHOT_LIST_WORDS = 208 + LIST_CHANNEL_COUNT * (LIST_SAMPLE_WORDS / 2) };

void snapshot_list_save(const Cpu *cpu, uint64_t *words);
bool snapshot_list_load(Cpu *cpu, const uint64_t *words);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
