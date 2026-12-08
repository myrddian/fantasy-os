/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "disk.h"

#include "internal.h"

static void start_command(uint8_t *state, uint32_t command)
{
    reg_write(state, DISK_STATUS, DISK_BUSY);
    reg_write(state, DISK_COMMAND, command);
    uint32_t service = reg_read(state, DISK_SERVICE);
    if (service == CONS32_DISK_EXTERNAL) {
        uint32_t tag = reg_read(state, DISK_TAG) + 1;
        reg_write(state, DISK_TAG, tag == 0 ? 1u : tag);
    }
    uint32_t delay = service == CONS32_DISK_EXTERNAL ? 0 : service == 0 ? 2 : service;
    reg_write(state, DISK_WAIT, delay);
}

uint64_t disk_start_read(uint8_t *state, uint32_t lba)
{
    if (lba >= CONS32_SECTOR_COUNT) {
        return BUS_REFUSAL(VALUE);
    }
    if (reg_read(state, DISK_STATUS) != DISK_IDLE) {
        return BUS_REFUSAL(BUSY);
    }
    reg_write(state, DISK_LBA, lba);
    start_command(state, DISK_READ);
    return CONS32_BUS_READY;
}

bool disk_read_matches(const uint8_t *state, uint32_t lba, enum disk_status status)
{
    return reg_read(state, DISK_LBA) == lba && reg_read(state, DISK_COMMAND) == DISK_READ &&
           reg_read(state, DISK_STATUS) == (uint32_t)status;
}

static uint64_t read_register(const uint8_t *state, uint32_t address)
{
    switch (address) {
    case DISK_LBA_ADDRESS:
        return CONS32_BUS_READY | reg_read(state, DISK_LBA);
    case DISK_STATUS_ADDRESS:
        return CONS32_BUS_READY | reg_read(state, DISK_STATUS);
    case DISK_SECTORS_ADDRESS:
        return CONS32_BUS_READY | CONS32_SECTOR_COUNT;
    default:
        return BUS_REFUSAL(DIRECTION);
    }
}

uint64_t disk_register_access(uint8_t *state, uint32_t address, bool write, uint32_t data)
{
    if (!write) {
        return read_register(state, address);
    }
    if (address == DISK_STATUS_ADDRESS || address == DISK_SECTORS_ADDRESS) {
        return BUS_REFUSAL(DIRECTION);
    }
    if (address == DISK_COMMAND_ADDRESS && data > DISK_WRITE) {
        return BUS_REFUSAL(VALUE);
    }
    if (reg_read(state, DISK_STATUS) == DISK_BUSY) {
        return BUS_REFUSAL(BUSY);
    }
    if (address == DISK_LBA_ADDRESS) {
        reg_write(state, DISK_LBA, data);
    } else if (data == DISK_ACKNOWLEDGE) {
        reg_write(state, DISK_STATUS, DISK_IDLE);
    } else if (reg_read(state, DISK_LBA) >= CONS32_SECTOR_COUNT) {
        reg_write(state, DISK_STATUS, DISK_INVALID);
        irq_raise(state, IRQ_DISK);
    } else {
        start_command(state, data);
    }
    return CONS32_BUS_READY;
}

uint64_t disk_buffer_access(uint8_t *state, uint32_t address, bool write, uint32_t data,
                            uint32_t lanes)
{
    if (reg_read(state, DISK_STATUS) == DISK_BUSY) {
        return BUS_REFUSAL(BUSY);
    }
    return device_transfer_bytes(state + SECTOR_OFFSET + (address - DISK_BASE), write, data,
                                 lanes);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
