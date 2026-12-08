/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_SYSTEM_DISK_H
#define CONS32_LIST_SYSTEM_DISK_H

#include "list_engine.h"

uint64_t list_disk_start(ListEngine *engine, uint8_t *devices, uint32_t channel, uint32_t ram_bytes);
bool list_disk_descriptor_valid(const ListChannel *channel);
void list_disk_tick(ListEngine *engine, const uint8_t *devices);
bool list_disk_cpu_write_locked(const ListEngine *engine, uint32_t address, uint32_t lanes);
uint64_t list_disk_read_word(const ListEngine *engine, uint8_t *devices, const ListRequest *request);
bool list_disk_state_valid(const ListEngine *engine, const uint8_t *devices, uint32_t ram_bytes);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
