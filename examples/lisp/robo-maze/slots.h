/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_SLOTS_H
#define ROBO_MAZE_SLOTS_H

#include <stdbool.h>
#include <stdint.h>

#define RM_SLOT_COUNT 3

typedef struct RmSlotInfo {
    bool occupied, described;
    uint32_t seed, floor, turns;
} RmSlotInfo;

/* Player slots are numbered 1..3. Each keeps two generations of its Lisp world. */
void rm_select_slot(int slot);
int rm_active_slot(void);
const char *rm_slot_band(int generation_file);
void rm_slot_info(int slot, RmSlotInfo *info);
void rm_slot_describe(uint32_t generation, uint32_t seed, uint32_t floor, uint32_t turns);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
