/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "disk.h"
#include "internal.h"

#include <string.h>

uint32_t cons32_disk_service(uint8_t *state, uint32_t service)
{
    if (reg_read(state, DISK_STATUS) != DISK_IDLE) {
        return 0;
    }
    reg_write(state, DISK_SERVICE, service);
    return 1;
}

static bool awaiting_reply(const uint8_t *state)
{
    return reg_read(state, DISK_SERVICE) == CONS32_DISK_EXTERNAL &&
           reg_read(state, DISK_STATUS) == DISK_BUSY && reg_read(state, DISK_WAIT) == 0;
}

uint32_t cons32_disk_request(const uint8_t *state, uint32_t *lba, uint32_t *tag,
                             uint8_t *write_sector)
{
    if (!awaiting_reply(state)) {
        return 0;
    }
    uint32_t command = reg_read(state, DISK_COMMAND);
    *lba = reg_read(state, DISK_LBA);
    *tag = reg_read(state, DISK_TAG);
    if (command == DISK_WRITE && write_sector != NULL) {
        memcpy(write_sector, state + SECTOR_OFFSET, CONS32_SECTOR_BYTES);
    }
    return command;
}

uint32_t cons32_disk_reply(uint8_t *state, uint32_t command, uint32_t lba, uint32_t tag,
                           uint32_t success, const uint8_t *read_sector)
{
    if (!awaiting_reply(state) || command != reg_read(state, DISK_COMMAND) ||
        lba != reg_read(state, DISK_LBA) || tag != reg_read(state, DISK_TAG) || success > 1 ||
        (success && command == DISK_READ && read_sector == NULL)) {
        return 0;
    }
    if (success && command == DISK_READ) {
        memcpy(state + SECTOR_OFFSET, read_sector, CONS32_SECTOR_BYTES);
    }
    reg_write(state, DISK_REPLY_ERROR, !success);
    reg_write(state, DISK_WAIT, 1);
    return 1;
}

bool disk_state_valid(const uint8_t *state)
{
    uint32_t status = reg_read(state, DISK_STATUS);
    uint32_t command = reg_read(state, DISK_COMMAND);
    uint32_t wait = reg_read(state, DISK_WAIT);
    uint32_t service = reg_read(state, DISK_SERVICE);
    uint32_t error = reg_read(state, DISK_REPLY_ERROR);
    if (status > DISK_IO_ERROR || command > DISK_WRITE || error > 1) {
        return false;
    }
    if (status != DISK_BUSY) {
        return wait == 0 && error == 0;
    }
    if (command == DISK_ACKNOWLEDGE || reg_read(state, DISK_LBA) >= CONS32_SECTOR_COUNT) {
        return false;
    }
    if (service == CONS32_DISK_EXTERNAL) {
        return reg_read(state, DISK_TAG) != 0 && wait <= 1 && (!error || wait == 1);
    }
    /* Old snapshots carry the outstanding portion of their 32-edge image reply. */
    return !error && wait != 0 && wait <= (service == 0 ? 32u : service);
}

void disk_tick(uint8_t *state)
{
    uint32_t wait = reg_read(state, DISK_WAIT);
    if (wait == 0) {
        return;
    }
    reg_write(state, DISK_WAIT, wait - 1);
    if (wait != 1) {
        return;
    }
    if (reg_read(state, DISK_REPLY_ERROR)) {
        reg_write(state, DISK_REPLY_ERROR, 0);
        reg_write(state, DISK_STATUS, DISK_IO_ERROR);
    } else {
        uint8_t *sector = state + SECTOR_OFFSET;
        uint8_t *image = state + CONS32_DISK_OFFSET + CONS32_SECTOR_BYTES * reg_read(state, DISK_LBA);
        bool resident = reg_read(state, DISK_SERVICE) != CONS32_DISK_EXTERNAL;
        if (resident && reg_read(state, DISK_COMMAND) == DISK_READ) {
            memcpy(sector, image, CONS32_SECTOR_BYTES);
        } else {
            memcpy(image, sector, CONS32_SECTOR_BYTES);
        }
        reg_write(state, DISK_STATUS, DISK_COMPLETE);
    }
    irq_raise(state, IRQ_DISK);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
