/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_SAMPLE_H
#define CONS32_LIST_SAMPLE_H

#include "list_engine.h"

bool list_sample_header_valid(const ListChannel *job, const uint32_t *pair, uint32_t pc);
void list_sample_prepare(ListChannel *job);
bool list_sample_request(const ListChannel *job, ListRequest *request);
void list_sample_complete(ListEngine *engine, uint32_t index, uint32_t word);
void list_sample_commit(ListEngine *engine, uint8_t *devices, uint64_t edge);
void list_sample_events(ListEngine *engine, const ListDeviceView *view);
bool list_sample_snapshot_valid(const ListChannel *job);
bool list_sample_waiting(const ListChannel *job);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
