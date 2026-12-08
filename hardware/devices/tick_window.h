/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_TICK_WINDOW_H
#define CONS32_TICK_WINDOW_H

#include <stdint.h>

/* Edges before the next device event, with no intervening I/O to the devices. */
uint32_t device_quiet_edges(const uint8_t *state);

/* Applies up to device_quiet_edges() edges of counter changes without crossing an event. */
void device_advance_quiet(uint8_t *state, uint32_t edges);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
