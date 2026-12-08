/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SEQUENCER_H
#define CONS32_SEQUENCER_H

#include "cpu_state.h"

/* The only edge entry point. Returns a cons32_event. */
uint32_t cons32_sequencer_edge(Cpu *cpu, uint64_t response);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
