/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_SNAPSHOT_LIST_CHECK_H
#define CONS32_SNAPSHOT_LIST_CHECK_H

#include "cpu_state.h"

/* Component validation admits a v6 CPU against a provisional maximum RAM size. */
bool snapshot_list_cpu_valid(const Cpu *cpu);
bool snapshot_list_devices_valid(const Cpu *cpu, const uint8_t *devices, uint32_t ram_bytes);

bool snapshot_list_timing_valid(const Cpu *cpu, bool graphics_v2);
bool snapshot_list_timing_devices_valid(const Cpu *cpu, const uint8_t *devices);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
