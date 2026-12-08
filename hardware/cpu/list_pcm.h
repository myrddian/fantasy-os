/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LIST_PCM_H
#define CONS32_LIST_PCM_H

#include "list_engine.h"

/* These observations precede the current CPU MMIO response and remain fixed for this edge. */
typedef struct {
    uint32_t owner, tail, occupancy;
} ListPcmView;

ListPcmView list_pcm_view(const ListEngine *engine, const uint8_t *devices);
bool list_pcm_request(const ListEngine *engine, const ListPcmView *before, const uint8_t *devices,
                      uint32_t index, ListRequest *request);
void list_pcm_complete(ListEngine *engine, uint8_t *devices, const ListRequest *request,
                       uint64_t reply);
uint32_t list_pcm_mix(ListEngine *engine, uint8_t *devices, uint32_t prior_owner);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
