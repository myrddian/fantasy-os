#ifndef CONS32_LIST_SYSTEM_CONSOLE_H
#define CONS32_LIST_SYSTEM_CONSOLE_H

#include "list_engine.h"

uint64_t list_console_start(ListEngine *engine, const uint8_t *devices, uint32_t index,
                            uint32_t ram_bytes);
bool list_console_descriptor_valid(const ListChannel *job);
bool list_console_state_valid(const ListEngine *engine, const uint8_t *devices, uint32_t ram_bytes);
bool list_console_glyph_claimed(const ListEngine *engine);
uint64_t list_console_guard(ListEngine *engine, uint32_t address, uint32_t value, uint32_t lanes,
                            const ListRequest *request);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
