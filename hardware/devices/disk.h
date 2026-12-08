/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_DISK_H
#define CONS32_DISK_H

#include <stdbool.h>
#include <stdint.h>

#define DISK_BASE UINT32_C(0xf0054000)
#define DISK_LBA_ADDRESS (DISK_BASE + UINT32_C(512))
#define DISK_STATUS_ADDRESS (DISK_BASE + UINT32_C(516))
#define DISK_COMMAND_ADDRESS (DISK_BASE + UINT32_C(520))
#define DISK_SECTORS_ADDRESS (DISK_BASE + UINT32_C(524))

enum disk_command { DISK_ACKNOWLEDGE, DISK_READ, DISK_WRITE };
enum disk_status { DISK_IDLE, DISK_BUSY, DISK_COMPLETE, DISK_INVALID, DISK_IO_ERROR };

/* The ordinary device window. The bus decoder validates alignment and lanes first. */
uint64_t disk_register_access(uint8_t *state, uint32_t address, bool write, uint32_t data);
uint64_t disk_buffer_access(uint8_t *state, uint32_t address, bool write, uint32_t data,
                            uint32_t lanes);

void disk_tick(uint8_t *state);
bool disk_state_valid(const uint8_t *state);

/* A system job sets LBA and starts the same controller READ as an ordinary command. */
uint64_t disk_start_read(uint8_t *state, uint32_t lba);
bool disk_read_matches(const uint8_t *state, uint32_t lba, enum disk_status status);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
